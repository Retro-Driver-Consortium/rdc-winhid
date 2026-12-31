# SPDX-License-Identifier: GPL-2.0-or-later
"""Build and run the C89 PLAN and APPLY fixtures with python -I."""
import argparse
from concurrent.futures import ThreadPoolExecutor
import io
import os
from pathlib import Path
import re
import runpy
import shutil
import subprocess
import sys
from tempfile import TemporaryDirectory, gettempdir
import threading

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[3]


def compiler():
    configured = os.environ.get("MSVC6DIR")
    kit = Path(configured) if configured else ROOT / "tools" / "msvc600"
    vc = kit / "VC98"
    cl = vc / "Bin" / "CL.EXE"
    env = dict(os.environ)
    if cl.is_file():
        directories = [str(cl.parent), str(kit / "Common" / "MSDev98" / "Bin")]
        env["PATH"] = os.pathsep.join(directories + [env["PATH"]])
        env["INCLUDE"] = str(vc / "Include")
        env["LIB"] = str(vc / "Lib")
        return [str(cl), "/nologo", "/TC", "/W3", "/WX", "/Za", "/MT", "/O2"], "/Fe", "/I", env
    gcc = shutil.which("gcc")
    if gcc:
        return [gcc, "-std=c89", "-pedantic", "-Wall", "-Wextra", "-Werror"], "-o", "-I", env
    raise SystemExit("Set MSVC6DIR to the installed kit or put gcc on PATH.")


# A caught mutant can take about 90 s alone and several times that when other
# builds share the machine, so the limit is generous; a hang still ends the run.
INVOKE_TIMEOUT = 600


def invoke(args, cwd, env):
    flags = subprocess.CREATE_NO_WINDOW if os.name == "nt" else 0
    return subprocess.run(args, cwd=cwd, env=env, capture_output=True, text=True,
                          timeout=INVOKE_TIMEOUT, creationflags=flags)


# How many builds and runs of a list of planted faults go at once. Each has a
# folder of its own; the fixtures share nothing else of the machine.
WORKERS = max(1, int(os.environ.get("RDCH_JOBS") or 4))


class ThreadOutput:
    """Stands in for sys.stdout while faults run side by side: what a worker
    prints is kept, to be printed whole and in the faults' order."""

    def __init__(self, stream):
        self.stream, self.kept = stream, threading.local()

    def write(self, text):
        return getattr(self.kept, "text", self.stream).write(text)

    def flush(self):
        getattr(self.kept, "text", self.stream).flush()


def side_by_side(build, items, work):
    """work(folder, item) for every item, WORKERS at a time, each with a new
    folder under build. The first failure in the items' order ends the run,
    as it does one after another; the items not begun by then are left out."""
    items = list(items)
    group = len(list(build.glob("side-*")))
    folders = [build / f"side-{group}-{index}" for index in range(len(items))]
    for folder in folders:
        folder.mkdir()
    output = ThreadOutput(sys.stdout)

    def one(folder, item):
        output.kept.text = io.StringIO()
        try:
            work(folder, item)
            return output.kept.text.getvalue(), None
        except BaseException as failure:
            return output.kept.text.getvalue(), failure
        finally:
            del output.kept.text

    sys.stdout = output
    try:
        with ThreadPoolExecutor(max_workers=WORKERS) as workers:
            jobs = [workers.submit(one, folder, item) for folder, item in zip(folders, items)]
            try:
                for job in jobs:
                    text, failure = job.result()
                    print(text, end="", flush=True)
                    if failure is not None:
                        raise failure
            finally:
                for job in jobs:
                    job.cancel()
    finally:
        sys.stdout = output.stream


# setupapply.c reads its records back all the time, and three quarters of a
# fixture's time went to its four-bit checksum. The builds with a planted fault
# take this one, which gives the same sums from eight bytes at once; the
# readings of the unchanged sources keep the product's own.
QUICK_CHECKSUM = """static unsigned long checksum(const void *p, unsigned length)
{
    static unsigned long table[8][256];
    const unsigned char *bytes = p;
    const unsigned first = offsetof(struct setup_header, checksum);
    unsigned long crc = U32_MAXIMUM, low, high;
    unsigned i, k;
    if (!table[0][1]) {
        for (i = 0; i < 256; ++i) {
            for (low = i, k = 0; k < 8; ++k)
                low = low & 1 ? (low >> 1) ^ 0xedb88320UL : low >> 1;
            table[0][i] = low;
        }
        for (k = 1; k < 8; ++k)
            for (i = 0; i < 256; ++i)
                table[k][i] = (table[k - 1][i] >> 8) ^ table[0][table[k - 1][i] & 255];
    }
    for (i = 0; i < length && (i < first + sizeof(unsigned long) || (i & 7)); ++i) {
        if (i < first || i >= first + sizeof(unsigned long))
            crc ^= bytes[i];
        crc = (crc >> 8) ^ table[0][crc & 255];
    }
    for (; length - i >= 8; i += 8) {
        low = crc ^ *(const unsigned long *)(bytes + i);
        high = *(const unsigned long *)(bytes + i + 4);
        crc = table[7][low & 255] ^ table[6][(low >> 8) & 255] ^ table[5][(low >> 16) & 255] ^ table[4][low >> 24] ^
              table[3][high & 255] ^ table[2][(high >> 8) & 255] ^ table[1][(high >> 16) & 255] ^ table[0][high >> 24];
    }
    for (; i < length; ++i)
        crc = (crc >> 8) ^ table[0][(crc ^ bytes[i]) & 255];
    return crc ^ U32_MAXIMUM;
}
"""
CHECKSUM = re.compile(r"static unsigned long checksum\(const void \*p, unsigned length\)\n\{\n.*?\n\}\n", re.S)
checksum_lock = threading.Lock()
checksum_checked = False


def product_checksum(source):
    found = CHECKSUM.findall(source)
    if len(found) != 1:
        raise SystemExit("setupapply.c: expected one checksum function")
    return found[0]


def check_quick_checksum(build):
    """Both sums of the same bytes, at every short length and some long ones."""
    product = product_checksum((HERE.parent / "setupapply.c").read_text(encoding="ascii"))
    folder = build / "quick-checksum"
    folder.mkdir()
    source = folder / "tchecksum.c"
    source.write_text("""#include <stddef.h>
#include <stdio.h>
#include "setupcore.h"
#define U32_MAXIMUM 0xffffffffUL
""" + product.replace(" checksum(", " product_sum(", 1) + QUICK_CHECKSUM.replace(" checksum(", " quick_sum(", 1) + """
static unsigned long bytes[10240];
int main(void)
{
    unsigned i, length, compared = 0;
    unsigned long seed = 1;
    for (i = 0; i < 10240; ++i)
        bytes[i] = seed = seed * 1664525UL + 1013904223UL;
    for (length = 0; length <= sizeof(bytes); length += length < 2000 ? 1 : 977, ++compared) {
        ((unsigned char *)bytes)[length / 2] ^= 1;
        if (product_sum(bytes, length) != quick_sum(bytes, length))
            return 1;
    }
    printf("quick checksum: %u lengths agree\\n", compared);
    return compared < 2000;
}
""", encoding="ascii")
    cmd, output_flag, include_flag, env = compiler()
    env.update(TEMP=str(folder), TMP=str(folder), TMPDIR=str(folder))
    exe = folder / "tchecksum.exe"
    built = invoke(cmd + [include_flag + str(HERE.parent), str(source), output_flag + str(exe)], folder, env)
    require_built(built)
    reading = invoke([str(exe)], folder, env)
    if reading.returncode or "lengths agree" not in reading.stdout:
        raise SystemExit("The quick checksum differs from the product's.")


def quicker_apply(build, apply):
    """For a build with a planted fault: apply, or a copy with the quick checksum."""
    global checksum_checked
    if not apply or compiler()[1] != "/Fe":
        return apply
    with checksum_lock:
        if not checksum_checked:
            check_quick_checksum(build)
            checksum_checked = True
    source = apply.read_text(encoding="ascii")
    quick = build / "apply-quick.c"
    quick.write_text(source.replace(product_checksum(source), QUICK_CHECKSUM), encoding="ascii")
    return quick


def require_built(built, mutant=None):
    """Stop the suite on a build failure. A mutant that does not compile is
    never counted as caught: it must build and then fail its named check."""
    if built.returncode:
        label = (f"mutant '{mutant}' did not build; its replacement text must compile"
                 if mutant else "fixture build failed")
        raise SystemExit(f"{label}\n{built.stdout}{built.stderr}")


def run(build, planner, apply=None, focused=False, use_fake=False, fake=None, fixture_arg=None,
        mutant=None):
    cmd, output_flag, include_flag, env = compiler()
    if mutant and output_flag != "/Fe":
        # A planted fault may leave a helper or a parameter without its use.
        cmd += ["-Wno-error=unused-function", "-Wno-error=unused-parameter"]
    env.update(TEMP=str(build), TMP=str(build), TMPDIR=str(build))
    if mutant:
        apply = quicker_apply(build, apply)
    exe = build / "tplan.exe"
    binary = [output_flag + str(exe)] if output_flag == "/Fe" else [output_flag, str(exe)]
    test = HERE / ("tapply.c" if apply else "tplan.c")
    sources = [str(test), str(planner)]
    if fake:
        cmd.append(include_flag + str(HERE))
    if apply or use_fake:
        sources.append(str(fake or HERE / "fakesys.c"))
    else:
        cmd.append("/DPLAN_ONLY" if output_flag == "/Fe" else "-DPLAN_ONLY")
    if apply:
        sources.append(str(apply))
    built = invoke(cmd + [include_flag + str(HERE.parent)] + sources + binary, build, env)
    require_built(built, mutant)
    return invoke([str(exe)] + ([fixture_arg] if fixture_arg else (["focused"] if focused else [])), build, env)


# setup_folder_text and setup_folder_fits, one condition at a time.
FOLDER_MUTATIONS = (
    ("a server's folder", "text[1] != ':' || text[2] != '\\\\'", "0"),
    ("a drive letter", "lower(text[0]) < 'a' || lower(text[0]) > 'z' || ", ""),
    ("the final backslash", "if (n > 3 && text[n - 1] == '\\\\')", "if (0)"),
    ("81 characters", "if (n > SETUP_FOLDER_LONGEST)", "if (n > SETUP_FOLDER_LONGEST + 1)"),
    ("control and national characters", "if (text[i] < 32 || text[i] > 126)", "if (0)"),
    ("a barred character", "if (text[i] == *p)", "if (0)"),
    ("an empty name", "if (i == start || ", "if ("),
    ("a leading blank", "text[start] == ' ' || ", ""),
    ("a final dot", "text[i - 1] == '.' || ", ""),
    ("a final blank", "text[i - 1] == ' ' ||\n", "\n"),
    ("a device", "device_name(text + start, i - start))", "0)"),
    ("a device's extension", "n < length && name[n] != '.'", "n < length"),
    ("the port's number", "n == k + 1 && name[k] >= '1' && name[k] <= '9'", "n == k + 1"),
    ("the blanks of NT 3.x", "if (*p == ' ' && !blanks)", "if (0)"),
    ("the volume's longest name", "if (name > longest ||", "if ("),
    ("8.3", "(longest <= 12 && ", "(0 && "),
    ("two dots", "dots > 1 || ", ""),
    ("a whole name", "return !*path || *path == '\\\\';", "return 1;"),
    ("/dir= with a removal", "((flags & FOLDER) && (provider || (flags & (UNINSTALL | CONTINUATION)))) ||", ""),
)


def build_args(build, source):
    cmd, output_flag, include_flag, env = compiler()
    env.update(TEMP=str(build), TMP=str(build), TMPDIR=str(build))
    exe = build / "targs.exe"
    binary = [output_flag + str(exe)] if output_flag == "/Fe" else [output_flag, str(exe)]
    built = invoke(cmd + [include_flag + str(HERE.parent), str(HERE / "targs.c"), str(source)] + binary, build, env)
    if built.returncode:
        raise SystemExit(built.stdout + built.stderr)
    return invoke([str(exe)], build, env)


def run_args(build):
    source = HERE.parent / "setupargs.c"
    reading = build_args(build, source)
    print(reading.stdout, end="")
    if reading.returncode:
        raise SystemExit(reading.stderr or reading.returncode)
    original = source.read_text(encoding="ascii")
    for name, before, after in FOLDER_MUTATIONS:
        if original.count(before) != 1:
            raise SystemExit(f"{name}: expected one mutation site")
        changed = build / "setupargs-mutant.c"
        changed.write_text(original.replace(before, after), encoding="ascii")
        reading = build_args(build, changed)
        if not reading.returncode or "FAIL line" not in reading.stdout:
            raise SystemExit(f"{name}: the mutant passed")
    print(f"{len(FOLDER_MUTATIONS)} folder mutations rejected", flush=True)


MUTATIONS = (
    ("omit the I2C client stand-down boot",
     "                     VERIFY_I2C_STOOD_DOWN, VERIFY_PLATFORM_I2C);",
     "                     VERIFY_OBJECT, VERIFY_PLATFORM_I2C);"),
    ("omit registry key declarations",
     "o.kind == OBJ_SUBTREE || o.kind == OBJ_VALUE ||",
     "o.kind == OBJ_SUBTREE ||"),
    ("unattended takeover consent accepted",
     "if (p->consent && p->request.mode != SETUP_INTERACTIVE)", "if (0)"),
    ("absent platform I2C Start restored",
     "if (removed_i2c_owner(d, e))\n                change(&p, old, &e->live, d->bit, STEP_INVENTORY, 0, 1);",
     "if (removed_i2c_owner(d, e))\n                change(&p, old, &e->original, d->bit, STEP_WRITE, 1, 1);"),
    ("accept changed displayed payload", "if (d->plan_digest != setup_plan_digest(p))",
     "if (0)"),
    ("collateral ownership switch admitted", "!owner_effect_safe(s, effect)",
     "(effect->track && !owner_effect_safe(s, effect) && s->ownership)"),
    ("retire standard Parameters before last owner", "if (owners & ~d->bit)\n                continue;",
     "if (!owners)\n                continue;"),
    ("stock switch reordered",
     "        change(p, svc, &enabled, d->bit, STEP_WRITE, 1, 0);\n"
     "        change(p, old, &off, d->bit, STEP_WRITE, 1, 0);",
     "        change(p, old, &off, d->bit, STEP_WRITE, 1, 0);\n"
     "        change(p, svc, &enabled, d->bit, STEP_WRITE, 1, 0);"),
    ("inverse discarded", "    s->inverse = *from;", "    s->inverse = absent;"),
    ("pure handback boundary skipped", "if (handbacks || out->count >= handback_start)",
     "if (handbacks && installs)"),
    ("mixed handback boundary skipped", "if (handbacks || out->count >= handback_start)",
     "if (handbacks && !installs)"),
    ("preview authorized", "    if (p->preview)\n        return REASON_REQUEST;",
     "    if (p->preview)\n        return REASON_NONE;"),
    ("wrong architecture admitted", "s->os > OS_NT40 || s->arch != ARCH_X86)))",
     "s->os > OS_NT40)))"),
    ("stale decision admitted", "d->observation != observation || p->observation != observation",
     "(!observation && d->observation != p->observation)"),
    ("takeover consent skipped", "    if ((d->consent & p->consent) != p->consent)",
     "    if (d->consent && (d->consent & p->consent) != p->consent)"),
    ("foreign installation accepted", "!equal(s->root, s->record_root)",
     "!s->root"),
    ("user settings overwritten", "same(now, &e->old_default))) {",
     "known(now))) {"),
    ("Diagnostics left behind",
     "        change(p, diag, &diagnostics->original, d->bit, STEP_WRITE, 0, 1);",
     "        (void)diag;"),
    ("first original replaced", "    s->first_original = *original;",
     "    s->first_original = *from;"),
    ("live platform port hold removed", "s->platform_ports || (s->takeover & CMP_PS2)",
     "(s->takeover & CMP_PS2)"),
    ("planned platform port hold removed", "s->platform_ports || (s->takeover & CMP_PS2)",
     "s->platform_ports"),
    ("I2C keyboard port without a PS/2 keyboard on NT 3.1",
     "p->sys->os == OS_NT31 && !p->sys->independent_input &&", "p->sys->os == OS_NT31 && 0 &&"),
    ("I2C keyboard beside PS/2 refused on NT 3.1", "        if (!s->class_safe)\n            return REASON_CLASS;",
     "        if (!s->class_safe || (s->os == OS_NT31 && s->i2c_keyboard))\n            return REASON_CLASS;"),
    ("I2C timed verifier omitted", "s->i2c_verify = i2c;",
     "s->i2c_verify = i2c == VERIFY_RDC_I2C ? VERIFY_BOOT : i2c;"),
    ("I2C stand-down overlooked",
     "if ((installs & CMP_HIDI) && !s->i2c_owner_clear) {",
     "if ((installs & CMP_HIDI) && i2c_new_takeover(p)) {"),
    ("competing handback admitted",
     "if (s->competing & bit)\n        return REASON_OWNER;\n    if (bit == CMP_PS2)",
     "if (bit == CMP_PS2)"),
    ("missing bus produces blocked-only pending", "out->count || pending ? EXIT_PENDING",
     "out->count || pending || out->reason == REASON_PLATFORM_BUS ? EXIT_PENDING"),
    ("blocked reasons collapsed", "target->reason = reason;",
     "target->reason = reason == REASON_PLATFORM_BUS ? REASON_OWNER : reason;"),
    ("pending preview omitted", "out->recovery_required = reason == REASON_PENDING && s->pending;",
     "out->recovery_required = 0;"),
    ("fixed 256-step cap retained", "p->out->count >= SETUP_LIMIT", "p->out->count >= 256"),
    ("deferred staging bypassed", "installs &= ~*staged;", "installs &= ~0U;"),
    ("deferred deletion treated as queue absence", "queue->intended.type = SETUP_DELETE;",
     "queue->intended = absent;"),
    ("class membership discarded on equality", "if (required != owners &&",
     "if ((!same(current(p, &o), &enabled)) && required != owners &&"),
    ("class restore qualification ignored", "(affected & ~p->sys->class_restore_safe)",
     "(affected & 0U)"),
    ("retained data consumed without readback",
     "if (same(from, to) && action != STEP_INVENTORY &&", "if (same(from, to) &&"),
    ("shared retained value consumed", "if (use_saved && (saved->flags & ENTRY_SHARED))",
     "if (use_saved && !(saved->flags & ENTRY_SHARED))"),
    ("unowned calibration retired",
     "(!user && !(e->flags & ENTRY_OWNED)) || (e->flags & ENTRY_SHARED) ||\n            !known(&e->live)",
     "(!user && !(e->flags & ENTRY_OWNED) && !calibration) || (e->flags & ENTRY_SHARED) ||\n            !known(&e->live)"),
    ("foreign Diagnostics allowed",
     "((!driver_diagnostics && undo_reason(p, diagnostics) != REASON_NONE) ||\n         diagnostics->owners != d->bit ||",
     "((diagnostics->flags & ENTRY_SHARED) ||"),
    ("verified handback forgotten", "int verified = (p->sys->handback_verified & d->bit) != 0;",
     "int verified = 0;"),
    ("unverified handback accepted", "int verified = (p->sys->handback_verified & d->bit) != 0;",
     "int verified = (p->sys->handback_verified & d->bit) != 0 || (installed && installed->live.bytes[0] == 4);"),
    ("agent stop omitted", "stop->action = STEP_STOP_AGENT;", "stop->action = STEP_INVENTORY;"),
    ("logon entry removed after image", "e->object.kind == OBJ_FILE ? 1 : 0",
     "e->object.kind == OBJ_FILE ? 0 : 1"),
    ("registration displacement consent omitted", "p->out->consent |= CMP_COMMON;",
     "p->out->consent |= 0;"),
    ("affected objects omitted", "s->related_count = a->count;", "s->related_count = 0;"),
    ("undeclared routes allowed", "if (!(p->sys->exact_routes & (1U << s->object.kind)))",
     "if (p->sys->exact_routes && !s->object.name[0])"),
    ("unterminated value accepted", "terminated(o->value, sizeof(o->value));",
     "sizeof(o->value) != 0;"),
    ("snapshot bound dropped", "s->length <= SETUP_DATA;\n}\n\nstatic int valid_entries",
     "1;\n}\n\nstatic int valid_entries"),
    ("stale generation admitted", "d->generation != generation || p->generation != generation",
     "d->generation != p->generation || (!generation && p->generation)"),
    ("changed options accepted", "d->request.purge != p->request.purge ||", ""),
    ("missing independent self-removal continuation admitted",
     "!same(&e->live, &e->original) && !p->sys->self_remove_ready && !running)",
     "!same(&e->live, &e->original) && !p->sys->deferred_files && !running)"),
    ("foreign Diagnostics descendants overlooked",
     "if (under(e->object.name, d->diagnostics) && e != diagnostics &&",
     "if (!under(e->object.name, d->diagnostics) && e == diagnostics &&"),
    ("released I2C verified as RDC input",
     "platform_i2c ? VERIFY_PLATFORM_I2C : VERIFY_RELEASED_I2C",
     "platform_i2c ? VERIFY_PLATFORM_I2C : VERIFY_RDC_I2C"),
    ("loaded driver retired immediately",
     "if (e->object.kind == OBJ_FILE && (e->flags & ENTRY_LOADED) &&\n"
     "        !unloads_for_retirement(p, e))\n        action = STEP_DEFER_FILE;",
     "if (component == CMP_COMMON && e->object.kind == OBJ_FILE && (e->flags & ENTRY_LOADED) &&\n"
     "        !unloads_for_retirement(p, e))\n        action = STEP_DEFER_FILE;"),
    ("restored Diagnostics lost to a later side effect",
     "if (r->track || owners || (s->retirement && (flags & ENTRY_OWNED))) {",
     "if (r->track || owners) {"),
    ("Diagnostics original discarded",
     "change(p, diag, &diagnostics->original, d->bit, STEP_WRITE, 0, 1);",
     "change(p, diag, &absent, d->bit, STEP_WRITE, 0, 1);"),
    ("shipped default refresh omitted",
     "        } else if (e && (e->flags & ENTRY_OWNED) && !same(&shipped, &e->old_default)) {",
     "        } else if (e && !(e->flags & ENTRY_OWNED) && !same(&shipped, &e->old_default)) {"),
    ("related effect original trusted",
     "r->first_original = *original;",
     "r->first_original = a->related[j].first_original;"),
    ("blocked projection reason collapsed", "e->reason = target->reason;", "e->reason = p->reason;"),
    ("component install failure aborts independent work",
     "if (!failed || p.error == REASON_CAPACITY) {",
     "if (failed || p.error == REASON_CAPACITY) {"),
    ("platform I2C stand-down boot omitted",
     "                boundary(&p, d->bit, VERIFY_BOOT, VERIFY_BOOT,",
     "                if (d->bit != CMP_HIDI) boundary(&p, d->bit, VERIFY_BOOT, VERIFY_BOOT,"),
    ("unrecorded I2C takeover admitted",
     "            if (!prior || !(prior->flags & ENTRY_OWNED) || !(prior->owners & CMP_HIDI) ||",
     "            if (prior && !(prior->flags & ENTRY_OWNED)) { } else if (!prior || !(prior->owners & CMP_HIDI) ||"),
    ("independent effect retirement skipped",
     "        if (!(owners & d->bit))\n            continue;",
     "        if (!(owners & d->bit) || !(flags & ENTRY_EFFECT))\n            continue;"),
    ("private step bytes exposed", "e->id = s->id;",
     "e->id = s->intended.bytes[0];"),
    ("device item without its component", "        if (drivers_after & d->components) {",
     "        if (1) {"),
    ("gone device item kept", "            shell_item(p, o, &e->original, 1);\n", ""),
    ("held driver loses its device item",
     "                   installs | (p->out->request.previous & (p->out->request.selected | p->kept)));",
     "                   installs);"),
    ("driver whose removal is held loses its item", "    if (kept && out->selected && !out->provider.owner[0])",
     "    if (0)"),
)


PLAN_ASSERTIONS = {
    "omit the I2C client stand-down boot": "off && i < plan.count && off->id < steps[i].id",
    "omit registry key declarations": "step && step->related_count == 2",
    "unattended takeover consent accepted": "== REASON_CONSENT",
    "absent platform I2C Start restored": "enable->action == STEP_INVENTORY",
    "accept changed displayed payload": "setup_authorize(&plan, &d, sys.observation, sys.generation) == REASON_STALE",
    "collateral ownership switch admitted": "plan.blocked == CMP_SMB && !plan.selected && !plan.count",
    "retire standard Parameters before last owner": "step->action == STEP_INVENTORY && step->owners_after == CMP_SMB",
    "stock switch reordered": "stage->id < enable->id && enable->id < disable->id",
    "inverse discarded": "enable->inverse.bytes[0] == 4",
    "pure handback boundary skipped": "enable->id < disable->id && disable->id < boundary",
    "mixed handback boundary skipped": "steps[i].handback == (CMP_PS2 | CMP_HIDI)",
    "preview authorized": "setup_authorize(&plan, &d, sys.observation, sys.generation) != REASON_NONE",
    "wrong architecture admitted": "plan.reason == REASON_FAMILY && !plan.count",
    "stale decision admitted": "sys.observation + 1, sys.generation) == REASON_STALE",
    "takeover consent skipped": "== REASON_CONSENT",
    "foreign installation accepted": "plan.reason == REASON_RECORD && !plan.count",
    "user settings overwritten": 'find(OBJ_VALUE, ps2_params, "DebugLevel", 0) == 0',
    "Diagnostics left behind": "retire->inverse.type == SETUP_BACKUP",
    "first original replaced": "enable->first_original.presence == STATE_ABSENT",
    "live platform port hold removed": "plan.reason == REASON_PLATFORM_PORT && !plan.count",
    "planned platform port hold removed": "plan.reason == REASON_PLATFORM_PORT && !plan.count",
    "I2C keyboard port without a PS/2 keyboard on NT 3.1": "plan.selected == CMP_HIDI && step && step->intended.bytes[0] == 1",
    "I2C keyboard beside PS/2 refused on NT 3.1": "plan.selected == req.selected",
    "I2C timed verifier omitted": "plan.steps[plan.count - 1].i2c_verify == VERIFY_RDC_I2C",
    "I2C stand-down overlooked": '!find(OBJ_SERVICE, "RDCHIDI", "", 0) && plan.reason == REASON_STAND_DOWN',
    "competing handback admitted": "plan.removed == CMP_PS2 && plan.selected == CMP_SMB",
    "missing bus produces blocked-only pending": "plan.result == EXIT_REFUSED && plan.reason == REASON_PLATFORM_BUS",
    "blocked reasons collapsed": "mask == (CMP_SMB | CMP_HIDI | CMP_HOSTED | CMP_SERIAL)",
    "pending preview omitted": "plan.recovery_required && plan.result == EXIT_DONE",
    "fixed 256-step cap retained": "plan.count > 256 && plan.result == EXIT_RESTART",
    "deferred staging bypassed": '!find(OBJ_START, "i8042prt", "", 0)',
    "deferred deletion treated as queue absence": "step->related[0].intended.type == SETUP_DELETE",
    "class membership discarded on equality": "step->owners_after == (CMP_SMB | CMP_HIDI)",
    "class restore qualification ignored": "plan.result == EXIT_PENDING && !plan.count && plan.reason == REASON_CLASS",
    "retained data consumed without readback": "step->action == STEP_INVENTORY && consume->after >= step->id",
    "shared retained value consumed": "s && s->intended.bytes[0] == 2",
    "unowned calibration retired": "!plan.count && plan.result == EXIT_PENDING",
    "foreign Diagnostics allowed": "!plan.removed && plan.blocked == CMP_PS2",
    "verified handback forgotten": 'plan.removed == CMP_PS2 && !find(OBJ_START, "i8042prt", "", 0)',
    "unverified handback accepted": "plan.result == EXIT_PENDING && !plan.count",
    "agent stop omitted": "agent->action == STEP_STOP_AGENT && agent->id < startup->id",
    "logon entry removed after image": "startup->id < step->id",
    "registration displacement consent omitted": "plan.consent & CMP_COMMON",
    "affected objects omitted": "step->related[0].intended.bytes[0] == 55",
    "undeclared routes allowed": "plan.reason == REASON_UNQUALIFIED && !plan.count",
    "unterminated value accepted": "plan.reason == REASON_EVIDENCE && !plan.count",
    "snapshot bound dropped": "plan.reason == REASON_EVIDENCE && !plan.count",
    "stale generation admitted": "sys.generation + 1) == REASON_STALE",
    "changed options accepted": "sys.observation, sys.generation) == REASON_STALE",
    "missing independent self-removal continuation admitted": '!find(OBJ_FILE, files[3], "", 0)',
    "foreign Diagnostics descendants overlooked": "plan.blocked_targets[0].object.kind == OBJ_VALUE",
    "released I2C verified as RDC input": "steps[i].i2c_verify == VERIFY_RELEASED_I2C",
    "loaded driver retired immediately": "step->action == STEP_DEFER_FILE && step->related_count == 1",
    "restored Diagnostics lost to a later side effect": "plan.blocked_targets[0].object.kind == OBJ_SUBTREE",
    "Diagnostics original discarded": "step->intended.bytes[0] == 8 && step->inverse.bytes[0] == 7",
    "shipped default refresh omitted": "step->intended.bytes[0] == 9 && step->shipped_default.bytes[0] == 1",
    "related effect original trusted": "step->related[0].first_original.bytes[0] == 15",
    "blocked projection reason collapsed": "event.reason == target->reason",
    "component install failure aborts independent work": "plan.selected == CMP_HIDI && plan.removed == CMP_PS2",
    "platform I2C stand-down boot omitted": "steps[i].id < enable->id && !steps[i].handback",
    "unrecorded I2C takeover admitted": "!plan.selected && plan.blocked == CMP_HIDI",
    "independent effect retirement skipped": "step->intended.bytes[0] == 15 && step->inverse.bytes[0] == 56",
    "private step bytes exposed": "!memcmp(&action, &changed_action, sizeof(action))",
    "device item without its component": "!find(OBJ_SHELL, group, \"Touchpad settings\", 0)",
    "gone device item kept": "s && s->retirement && !s->owners_after",
    "held driver loses its device item": "!s || !s->retirement",
    "driver whose removal is held loses its item": "!s || !s->retirement",
}


PARITY_MUTATIONS = (
    ("alter emitted DebugPort without changing its default",
     "        desired = shipped;\n",
     '        desired = equal(d->defaults[i].name, "DebugPort") ? dword(1) : shipped;\n'),
    ("normalized Start", "struct setup_snapshot enabled = service(d, 1);",
     "struct setup_snapshot enabled = service(d, 2);"),
    ("normalized Type",
     "double-NUL dependency list. */\n    s.bytes[0] = (unsigned char)start;\n    s.bytes[1] = 1;",
     "double-NUL dependency list. */\n    s.bytes[0] = (unsigned char)start;\n    s.bytes[1] = 2;"),
    ("normalized ErrorControl",
     "double-NUL dependency list. */\n    s.bytes[0] = (unsigned char)start;\n"
     "    s.bytes[1] = 1;\n    s.bytes[2] = 1;",
     "double-NUL dependency list. */\n    s.bytes[0] = (unsigned char)start;\n"
     "    s.bytes[1] = 1;\n    s.bytes[2] = 2;"),
    ("normalized DisplayName", "append(&s, d->display);", 'append(&s, "Changed");'),
    ("normalized Group", '    append(&s, d->display);\n    append(&s, "Pointer Port");',
     '    append(&s, d->display);\n    append(&s, "Pointer");'),
    ("normalized ImagePath", "append(&s, d->image);", 'append(&s, "other.sys");'),
    ("normalized dependencies", '     * order groups put plati2c before RDCHIDI. */\n    append(&s, "");',
     '     * order groups put plati2c before RDCHIDI. */\n    append(&s, d->bit == CMP_HIDI ? "plati2c" : "");'),
    ("keyboard class value", 'struct setup_snapshot enabled = dword(1);',
     'struct setup_snapshot enabled = dword(equal(key, KEYBOARD_CLASS) ? 2 : 1);'),
    ("pointer class value", 'struct setup_snapshot enabled = dword(1);',
     'struct setup_snapshot enabled = dword(equal(key, POINTER_CLASS) ? 2 : 1);'),
)


APPLY_MUTATIONS = (
    ("ask for a restart for loaded port writes", "undo_restarts_end",
     "            if (loaded)\n                j->observed[s->after] = AT_ORIGINAL;\n"
     "            else if (j->observed[s->after] != AT_ORIGINAL)\n                given = 1;",
     "            given = 1;"),
    ("take port writes of this boot as loaded", "undo_restarts_end",
     "int loaded = j.boot && w->facts.boot && j.boot != w->facts.boot;", "int loaded = 1;"),
    ("skip attributed collateral restoration", "s5_recorded_move",
     "        p->reconcile_inf) {", "        p->reconcile_inf && 0) {"),
    ("ignore failed collateral attribution", "s5_recorded_move",
     "        if (read != PORT_NO_CHANGE && read != PORT_OK)\n            return STOP;\n        read = read_target",
     "        read = read_target"),
    ("omit INF membership after restart", "s5_redetection_after_boot",
     "        if (inf_members_changed(p, s))\n            return BOOT_FAILED;\n", ""),
    ("omit INF membership after inverse write", "s5_redetection_on_inverse",
     "        if (inf_members_changed(p, s))\n            return STOP;\n        return effect",
     "        return effect"),
    ("omit INF post-publication inventory", "s5_redetection_residual",
     "    if (inf_members_changed(p, s))\n        return STOP;\n    if (value_keys(s)",
     "    if (value_keys(s)"),
    ("accept a non-current selector beside a current selector", "s5_journal_schema",
     " ||\n            (read == PORT_OK && h->version != SETUP_GENERATION_FORMAT &&\n"
     "             h->length == sizeof(*h) && h->checksum == checksum(h, sizeof(*h)))",
     ""),
    ("reject the expanded INF journal vector", "s5_journal_schema",
     "s->related_count > SETUP_EFFECT_LIMIT(s->object.kind)",
     "s->related_count > SETUP_RELATED_LIMIT"),
    ("accept an NT calibration permit from another boot", "calibration_progress",
     "return current_boot && current_boot == j->boot &&",
     "return (current_boot || !current_boot) &&"),
    ("read the enlarged prefix as historical progress", "legacy_finish_progress",
     "length = offsetof(struct setup_progress, calibration) - core_fields;",
     "length = offsetof(struct setup_progress, calibration);"),
    ("omit uninstall key deletion", "key_path_purge",
     "effect = remove_created_key(p, &s->object, &s->expected);",
     "effect = GOOD;"),
    ("skip completion of inflight registry key writes", "key_creation_continue",
     "if (value_keys(s) && finish_value_keys(p, s) != GOOD)",
     "if (value_keys(s) && !s->id && finish_value_keys(p, s) != GOOD)"),
    ("restart creation of journaled bootstrap keys", "key_creation_continue",
     "create_keys(p, s, 1) != GOOD", "create_keys(p, s, 0) != GOOD"),
    ("reuse another registry creation tag", "key_path_other_creation",
     "fields[5] = step->id * SETUP_RELATED_LIMIT + k;",
     "fields[5] = step->id;"),
    ("skip journaled registry key writes", "key_path_commit",
     "effect = create_keys(p, s, 0);",
     "effect = GOOD;"),
    ("skip journaled bootstrap key writes", "identity_key_path",
     "if (!same(&now, &absent) || create_keys(p, s, 1) != GOOD)",
     "if (!same(&now, &absent))"),
    ("remove created registry keys shallowest first", "key_path_inverse",
     "const struct setup_effect *e = &s->related[i - 1];",
     "const struct setup_effect *e = &s->related[s->related_count - i];"),
    ("require takeover consent again on forward resume", "input_owners",
     "    /* Forward consent was bound to the saved plan at admission. */",
     "    if (w->saved.plan.consent && r->mode != SETUP_INTERACTIVE)\n"
     "        return result(EXIT_REFUSED, REASON_CONSENT);"),
    ("reverse a later range using the transaction boot", "reverse_only_booted_range",
     "s->inverse_after == j->cursor && j->forward_booted[i] &&\n"
     "                   w->facts.boot != j->forward_boot[i]",
     "s->inverse_after == j->cursor && w->facts.boot != w->saved.plan.boot"),
    ("agent inverse skipped", "agent_recovery",
     "if (s->action == STEP_STOP_AGENT)\n        return p->targets->agent_state && qualify_set",
     "if (s->action == STEP_STOP_AGENT) return GOOD;\n    if (s->action == STEP_STOP_AGENT)\n"
     "        return p->targets->agent_state && qualify_set"),
    ("SMBus owner verification skipped", "input_owners",
     "if (s == PORT_OK && smb != VERIFY_OBJECT)",
     "if (s == PORT_OK && smb != VERIFY_OBJECT && b->smb_input.kind != OBJ_DEVICE)"),
    ("I2C owner verification skipped", "input_owners",
     "if (s == PORT_OK && i2c != VERIFY_OBJECT)",
     "if (s == PORT_OK && i2c != VERIFY_OBJECT && b->i2c_input.kind != OBJ_DEVICE)"),
    ("maximum APPLY count rejected", "journal_capacity",
     "if (a->count > a->capacity || a->count > SETUP_LIMIT",
     "if (a->count > a->capacity || a->count >= SETUP_LIMIT"),

    ("skip live revalidation", "admission", "!ok(p->revalidate(p->context, a, 0))", "0"),
    ("trust stale recovery display", "continuation", "r->displayed.checksum != j->checksum", "0"),
    ("ignore continuation operation", "continuation",
     "r->operation != w->saved.plan.request.operation", "0"),
    ("accept a foreign journal", "foreign_and_slots", "!same_text(a->root, w->facts.root)", "0"),
    ("discard the first original", "apply_lifecycle", "e->original = *original;",
     "e->original = *intended; (void)original;"),
    ("skip backup validation", "damaged_or_failed",
     "if (!shell_item_step(step) && !images_ok(p, step, a->provider.owner[0] ? &fresh : NULL))",
     "if (0)"),
    ("bypass intent flush", "damaged_or_failed", "ok(p->flush(p->context, k));",
     "(k == STORE_PROGRESS0 || k == STORE_PROGRESS1 || ok(p->flush(p->context, k)));"),
    ("skip backup materialization", "damaged_or_failed",
     "if (!ok(p->save(p->context, s)))", "if (0)"),
    ("skip target namespace flush", "interruptions",
     "(!t.namespace_flush || ok(t.namespace_flush(p->targets->context, o)))", "1"),
    ("ignore failed target readback", "damaged_or_failed",
     "if (read != PORT_OK)\n        return STOP;\n    if (!ok(written) || read != PORT_OK || !same(&got, s))",
     "if (!ok(written))"),
    ("treat same boot as restarted", "apply_lifecycle", "if (!cancel && j.boot == w->facts.boot)",
     "if (!cancel && !j.boot && j.boot == w->facts.boot)"),
    ("skip interactive input check", "apply_lifecycle",
     "verify_input(p, b, forward, mode)", "verify_input(p, b, forward, SETUP_INTERACTIVE)"),
    ("skip reverse boot", "reversal", "if (boundary) {", "if (boundary && !w->facts.boot) {"),
    ("remove an unrelated trigger", "continuation", "if (same(&now, &j->trigger_value)) {\n"
     "            if (!trigger_qualified(p, j, 1))\n                return STOP;\n"
     "            effect = replace(p, &j->trigger, &absent, &j->trigger_value);",
     "if (now.presence == STATE_PRESENT) {\n"
     "            effect = replace(p, &j->trigger, &absent, &now);"),
    ("a logon before the restart of an undo takes the continuation", "reversal_logon",
     "                goto failed;\n            if (!rearm(p, w, &j, mode))\n                goto failed;\n", "                goto failed;\n"),
    ("an undo is said to wait after its restart", "reversal_logon", "j->phase == WAIT_FILE) && j->boot == w->facts.boot;",
     "j->phase == WAIT_FILE);"),
    ("a logon before the restart takes the continuation", "continuation",
     "                goto failed;\n            if (!rearm(p, w, &j, mode))\n                goto failed;\n", "                goto failed;\n"),
    ("retire without mirroring selector", "apply_lifecycle",
     "if (!write_header(p, w, &h))\n        return 0;",
     "if (!h.sequence && !write_header(p, w, &h))\n        return 0;"),
    ("validate only the first header", "foreign_and_slots",
     "headers_present |= read != PORT_NO_CHANGE;",
     "headers_present |= read != PORT_NO_CHANGE;\n        if (i) read = PORT_NO_CHANGE;"),
    ("bypass all transaction barriers", "durable_gates", "ok(p->barrier(p->context))", "1"),
    ("remove immediate inverse owner check", "durable_gates",
     "        if (qualified != PORT_OK || !hidi_mutation_ready(p, w, s, 1))\n            return STOP;",
     "        if (!hidi_mutation_ready(p, w, s, 1))\n            return STOP;"),
    ("use forward input check during reversal", "early_boot",
     "verify = forward ? b->verify : b->inverse_verify", "verify = b->verify"),
    ("omit second intent checkpoint", "record_tears",
     "return checkpoint(p, w, j) && checkpoint(p, w, j);",
     "return checkpoint(p, w, j);"),
    ("omit selector readback", "record_tears",
     "||\n        p->read(p->context, header_slot(slot), &readback, sizeof(readback)) != PORT_OK ||\n"
     "        !valid(readback.version, readback.length, readback.checksum, &readback, sizeof(readback)) ||\n"
     "        readback.checksum != h->checksum",
     "|| ((void)&readback, 0)"),
    ("omit generation readback", "record_tears",
     "valid_generation(p, w, &w->inventory, &h, NULL) != 1 ||",
     "(w->inventory = w->candidate, 0) ||"),
    ("reverse after failed owner verifier", "early_boot",
     "return s;\n}\n\nenum boot_check", "return s == PORT_FAILURE ? PORT_CONFLICT : s;\n}\n\nenum boot_check"),
    ("omit restart for drained-in-stages queue", "split_deferred_boot",
     "return reverse ? recovery_result(w, &j, 1) : pending_restart_result(w, &j);",
     "return reverse ? recovery_result(w, &j, 1) : report(w, EXIT_PENDING, REASON_PENDING, &j, 0);"),
    ("flush before reporting a held file write", "held_file_write",
     "(o->kind == OBJ_FILE || o->kind == OBJ_SHELL)", "o->kind == OBJ_SHELL"),
    ("skip flush before unlink", "unlink_durability",
     "s->presence == STATE_ABSENT && !flush_target(p, o)))",
     "s->presence == STATE_ABSENT && 0))"),
    ("skip pending service hive flush", "held_service",
     "if (!flush_target(p, &a.steps[j.inflight - 1].object))",
     "if (0)"),
    ("take over without later recovery consent", "input_owners",
     "if (!advance && j.phase == WAIT_FORWARD &&",
     "if (advance && j.phase == WAIT_FORWARD &&"),
    ("forget takeover consent across an inverse boot", "input_owners",
     "if (j->reverse_end > end)", "if (j->reverse_end < end)"),
    ("ignore unverified group flush", "group_effects",
     "int durable = !flush || flush_target(p, &e->object);",
     "int durable = !flush || (flush_target(p, &e->object), 1);"),
    ("discard partial inverse durability", "group_effects",
     "undone = p->undo_partial(p->context, s);",
     "undone = p->undo_partial(p->context, s); if (!ok(undone)) return STOP;"),
    ("lose the failing group member", "group_effects",
     "if (details)\n            details[i] = (unsigned char)status;",
     "if (details)\n            details[i] = (unsigned char)(status == PORT_FAILURE ? PORT_OK : status);"),
    ("accept malformed reverse queue cursor", "record_validation",
     "(j->queued_inverse &&\n         ((j->phase",
     "(j->queued_inverse && j->phase == WAIT_FILE &&\n         ((j->phase"),
    ("register trigger with a collateral group", "unqualified_trigger",
     "if (!trigger_qualified(p, j, 0))", "if (0)"),
    ("register an unattended SCM trigger", "unattended_scm",
     "if ((mode == SETUP_INTERACTIVE || p->trigger_unattended) &&\n        (j.trigger_phase == TRIGGER_NONE || j.trigger_phase == TRIGGER_CONSUMED) &&\n        prepare_trigger(p, w, &j, 1) != GOOD)\n        goto failed;\n    return pending_restart_result",
     "if ((j.trigger_phase == TRIGGER_NONE || j.trigger_phase == TRIGGER_CONSUMED) &&\n"
     "        prepare_trigger(p, w, &j, 1) != GOOD)\n        goto failed;\n    return pending_restart_result"),
    ("ignore selector-to-generation checksum", "record_validation",
     "g->checksum == h->digest && ", ""),
)


BOOT_APPLY_MUTATIONS = (
    ("accept a replaceable legacy token alone", "legacy_token_boundary",
     "    if (token_only(p, b, forward))\n        return PORT_PENDING;\n", ""),
    ("hold deferred retirement after hand-back", "legacy_deferred_retirement",
     "    if (forward && j->forward_only && token_only(p, b, forward) &&",
     "    if (0 && forward && j->forward_only && token_only(p, b, forward) &&"),
    ("accept applied deferred files before hand-back", "legacy_staged_deferred",
     "forward && j->forward_only && token_only", "forward && token_only"),
)
APPLY_MUTATIONS += BOOT_APPLY_MUTATIONS


APPLY_ASSERTIONS = {
    "ask for a restart for loaded port writes": "i == 1 && !r.restart",
    "take port writes of this boot as loaded": ": r.restart",
    "accept a replaceable legacy token alone":
        "r.code == EXIT_PENDING && r.reason == REASON_PENDING && !work.inventory.generation",
    "hold deferred retirement after hand-back":
        "r.restart && state(&stock_port) == 1 && state(&displaced) == 1",
    "accept applied deferred files before hand-back":
        "r.code == EXIT_PENDING && r.reason == REASON_PENDING && !installed()",
    "skip attributed collateral restoration": "s5_restores == 1 && !state(package)",
    "ignore failed collateral attribution": "state(package) == 41",
    "omit INF membership after restart": "next_run(SETUP_INTERACTIVE).code == EXIT_FAILED",
    "omit INF membership after inverse write": "setup_inspect(&apply, &work, &stamp).code == EXIT_PENDING",
    "omit INF post-publication inventory": "start().code == EXIT_FAILED",
    "accept a non-current selector beside a current selector":
        "setup_inspect(&apply, &work, &stamp).reason == REASON_RECORD",
    "reject the expanded INF journal vector": "start().code == EXIT_RESTART",
    "accept an NT calibration permit from another boot": "fake.boot + 3",
    "read the enlarged prefix as historical progress": "setup_inspect(&apply, &work, &stamp).code == EXIT_DONE",
    "omit uninstall key deletion": "!state(&deep_key) && !state(&shallow_key)",
    "skip completion of inflight registry key writes": "r.code == EXIT_DONE && !r.restart",
    "restart creation of journaled bootstrap keys": "r.code == EXIT_DONE && !r.restart",
    "reuse another registry creation tag": "state(&deep_key) == 47 && r.unresolved",
    "skip journaled registry key writes": "start().code == EXIT_RESTART",
    "skip journaled bootstrap key writes": "start().code == EXIT_RESTART && state(&bootstrap_key)",
    "remove created registry keys shallowest first": "!state(&shallow_key) && !state(&deep_key)",
    "require takeover consent again on forward resume": "next_run(SETUP_UNATTENDED).code == EXIT_RESTART",
    "reverse a later range using the transaction boot": "reverse_restart(r) && !state(&rdc)",
    "register trigger with a collateral group": "!state(&trigger_item)",
    "register an unattended SCM trigger": "r.restart && !state(&trigger_item)",
    "agent inverse skipped": "reverse_restart(next_run(SETUP_INTERACTIVE)) && fake.agent.presence",
    "SMBus owner verification skipped": "reason == REASON_CONSENT && fake.writes == writes",
    "I2C owner verification skipped": "fake.last_verify == VERIFY_RDC_I2C",
    "maximum APPLY count rejected": "durable_store.length[STORE_PLAN] == sizeof(struct setup_saved_plan)",
    "skip live revalidation": "start().reason == REASON_STALE && !private_writes",
    "trust stale recovery display": "setup_continue(&apply, &work, &resume).reason == REASON_STALE",
    "ignore continuation operation": "setup_continue(&apply, &work, &resume).reason == REASON_STALE",
    "accept a foreign journal": "next_run(SETUP_INTERACTIVE).reason == REASON_RECORD",
    "discard the first original": "start().code == EXIT_RESTART && state(&stock_port) == 4",
    "skip backup validation": "start().reason == REASON_EVIDENCE",
    "bypass intent flush": "start().code == EXIT_FAILED && fake.writes == writes",
    "skip backup materialization": "start().code == EXIT_FAILED && state(&displaced) == 0x12",
    "skip target namespace flush": "complete_state(",
    "ignore failed target readback": "state(&displaced) == 1 && state(&stock_port) == 1",
    "treat same boot as restarted": "next_run(SETUP_INTERACTIVE).code == EXIT_RESTART",
    "skip interactive input check": "next_run(SETUP_UNATTENDED).code == EXIT_PENDING",
    "skip reverse boot": "reverse_restart(next_run(SETUP_INTERACTIVE))",
    "remove an unrelated trigger": "state(&trigger_item) == 1",
    "a logon before the restart of an undo takes the continuation":
        "state(&trigger_item) > 1 && state(&stock_port) == before",
    "an undo is said to wait after its restart": "stamp.sequence && !setup_undo_waits(&work)",
    "a logon before the restart takes the continuation":
        "next_run(SETUP_UNATTENDED).restart && state(&trigger_item) > 1",
    "retire without mirroring selector": "next_run(SETUP_INTERACTIVE).code == EXIT_DONE",
    "validate only the first header": "installed() && work.inventory.generation == 1",
    "bypass all transaction barriers": "!durable_store.length[STORE_HEADER0]",
    "remove immediate inverse owner check": "state(&worker) == 4 && durable_store.length[STORE_PLAN]",
    "use forward input check during reversal": "fake.last_verify == VERIFY_STOCK_INPUT",
    "omit second intent checkpoint": "a.inflight == b.inflight",
    "omit selector readback": "!durable_store.length[STORE_HEADER0]",
    "omit generation readback": "next_run(SETUP_INTERACTIVE).code == EXIT_FAILED && !tear_record",
    "ignore selector-to-generation checksum": "reason == REASON_RECORD",
    "reverse after failed owner verifier": "fake.writes == writes",
    "omit restart for drained-in-stages queue": "pending.restart",
    "flush before reporting a held file write": "r.reason == REASON_PENDING && held_writes == 1",
    "skip flush before unlink": "state(&readme) != 0",
    "skip pending service hive flush": "!held.restart",
    "take over without later recovery consent": "reason == REASON_CONSENT",
    "forget takeover consent across an inverse boot": "state(&smb) == 4 && state(&old_smb) == 4",
    "ignore unverified group flush": "!group_undo",
    "discard partial inverse durability": "!state(&svc) && state(&group_value) == 55",
    "lose the failing group member": "member_id == 1",
    "accept malformed reverse queue cursor": "reason == REASON_RECORD",
}


def reject_apply_mutation(build, planner, original, mutation):
    name, fixture, before, after = mutation
    sites = original.count(before)
    if not sites or (sites != 1 and name != "bypass all transaction barriers"):
        raise SystemExit(f"{name}: unexpected APPLY mutation site count {sites}")
    changed = build / "apply-mutant.c"
    changed.write_text(original.replace(before, after), encoding="ascii")
    reading = run(build, planner, changed, mutant=name)
    match = re.search(r"^(\d+) checks, ([1-9]\d*) failures$", reading.stdout, re.M)
    cuts = re.search(r"^[1-9]\d* first-install power cuts$", reading.stdout, re.M)
    expected = APPLY_ASSERTIONS[name]
    if (reading.returncode != 1 or not match or not cuts or
            not any(line.startswith(f"FAIL fixture {fixture} line ") and expected in line
                    for line in reading.stdout.splitlines())):
        failures = [line for line in reading.stdout.splitlines() if line.startswith("FAIL ")]
        excerpt = "\n".join(failures[:12] + reading.stdout.splitlines()[-4:])
        raise SystemExit(f"{name}: rejection missing in {fixture}\n{excerpt}{reading.stderr}")
    return f"Rejected {name} in {fixture} ({match[2]} failing checks)"



def check_inf_runtime_inventory(build):
    setup = HERE.parent
    check = runpy.run_path(str(setup / "build.py"))["check_runtime"]
    check(setup)
    fixture = build / "runtime-inventory"
    fixture.mkdir()
    for path in setup.glob("*.c"):
        (fixture / path.name).write_bytes(path.read_bytes())
    name = "wintrust.dll CryptCATAdminReleaseContext "
    inventory = fixture / "runtime-names.txt"
    lines = (setup / inventory.name).read_text(encoding="ascii").splitlines()
    for updated, expected in (
        ([line for line in lines if not line.startswith(name)],
         "unlisted runtime name wintrust.dll!CryptCATAdminReleaseContext"),
        # A name no Setup source resolves: portinf_trust.c uses every
        # wintrust.dll name it lists.
        (lines + ["wintrust.dll CryptCATEnumerateMember OS_OTHER Enumerate catalog members."],
         "unused runtime name wintrust.dll!CryptCATEnumerateMember"),
    ):
        inventory.write_text("\n".join(updated) + "\n", encoding="ascii")
        try:
            check(fixture)
        except ValueError as error:
            if expected in str(error):
                continue
            raise
        raise SystemExit("Runtime inventory accepted " + expected)
    print("2 INF runtime inventory mutations rejected")


FAKE_REGISTRY_MUTATIONS = (
    ("remove a non-empty key on uninstall", "key_path_retention",
     "state(&bootstrap_key) && residual",
     "(child->object.kind == OBJ_KEY || child->object.kind == OBJ_VALUE)",
     "child->object.kind == OBJ_KEY"),
    ("ignore the recorded key tag on uninstall", "key_path_replaced_on_purge",
     "state(&deep_key) == 91", "if (memcmp(&p->live, tag, sizeof(*tag)))",
     "if (!tag)"),
)


def reject_fake_registry_mutations(build, planner, apply):
    source = (HERE / "fakesys.c").read_text(encoding="ascii")

    def reject(build, mutation):
        name, fixture, assertion, before, after = mutation
        changed = build / "fake-registry-mutant.c"
        if source.count(before) != 1:
            raise SystemExit(f"{name}: expected one fake registry mutation site")
        changed.write_text(source.replace(before, after), encoding="ascii")
        reading = run(build, planner, apply, focused=True, fake=changed, mutant=name)
        failures = [line for line in reading.stdout.splitlines() if line.startswith("FAIL fixture ")]
        if reading.returncode != 1 or not any(
                line.startswith(f"FAIL fixture {fixture} line ") and assertion in line
                for line in failures):
            raise SystemExit(f"{name}: rejection missing\n{reading.stdout}{reading.stderr}")
        print(f"Rejected {name} in {fixture} ({len(failures)} failing checks)")

    side_by_side(build, FAKE_REGISTRY_MUTATIONS, reject)



def default_parity(source):
    """Check each typed Parameters default against both manual routes."""
    total = 0
    for service in ("RDCPS2", "RDCSMB", "RDCHIDI", "RDCTSER"):
        name = service.lower()
        table = re.search(rf"static const struct setting {name}\[\] = \{{(.*?)\n\}};",
                          source, re.S)
        rows = re.findall(r'\{\s*"(\w+)",\s*(0x[0-9a-f]+)UL\s*\}', table[1])
        defaults = {key: int(value, 16) for key, value in rows}
        for suffix, pattern in (
            ("REG", r'^"(\w+)"=dword:([0-9a-f]+)$'),
            ("INI", r"^\s+(\w+)\s*=\s*REG_DWORD\s+0x([0-9a-f]+)$"),
        ):
            text = (HERE.parent.parent / "inf" / f"{service}.{suffix}").read_text(
                encoding="ascii")
            section = re.search(rf"\\Services\\{service}\\Parameters\]?\n(.*?)(?=\n\[|\n\\|\Z)",
                                text, re.S)
            values = re.findall(pattern, section[1], re.M)
            expected = {key: int(value, 16) for key, value in values}
            if len(rows) != len(values) or len(defaults) != len(rows) or defaults != expected:
                raise SystemExit(f"{service}: Parameters differ from {suffix}")
        total += len(rows)
    print(f"{total} Parameters defaults match both manual routes")



def service_payload(text, service, suffix):
    section = re.search(rf"\\Services\\{service}\]?\n(.*?)(?=\n\[|\n\\|\Z)", text, re.S)[1]
    if suffix == "INI":
        rows = re.findall(r"^\s+(\w+) = (REG_\w+) (.+)$", section, re.M)
        fields = {name: (kind, value) for name, kind, value in rows}
        dependency_type, dependency = fields.pop("DependOnService", ("REG_MULTI_SZ", ""))
        if dependency_type != "REG_MULTI_SZ":
            raise SystemExit(f"{service}: INI dependency must be REG_MULTI_SZ")
        dependencies = b"".join(word.encode("ascii") + b"\0"
                                for word in re.findall(r'"([^"]+)"', dependency))
        dependencies += b"\0" if dependencies else b"\0\0"
        numeric, string = "REG_DWORD", "REG_SZ"
    else:
        rows = re.findall(r'^"(\w+)"=(?:([^\n":]+):([^\n]+)|"([^\n"]*)")$', section, re.M)
        fields = {name: (kind or "string", value if kind else quoted.replace("\\\\", "\\"))
                  for name, kind, value, quoted in rows}
        dependency = fields.pop("DependOnService", ("hex(7)", "00,00"))
        if dependency[0] != "hex(7)":
            raise SystemExit(f"{service}: incorrect dependency type")
        dependencies = bytes.fromhex(dependency[1].replace(",", " "))
        numeric, string = "dword", "string"
    scalars = ["Start", "Type", "ErrorControl"]
    strings = ["DisplayName", "Group", "ImagePath"]
    if (len(rows) != len(set(name for name, *_ in rows)) or
            fields.keys() != set(scalars + strings) or
            any(fields[key][0] != numeric for key in scalars) or
            any(fields[key][0] != string for key in strings)):
        raise SystemExit(f"{service}: unexpected service rows in {suffix}")
    return (bytes(int(fields[key][1], 16) for key in scalars) +
            b"".join(fields[key][1].encode("ascii") + b"\0" for key in strings) +
            dependencies)


def class_payload(text, name, suffix):
    section = re.search(rf"\\Services\\{name}\\Parameters\]?\n(.*?)(?=\n\[|\n\\|\Z)", text, re.S)
    if not section:
        return "0", "-"
    row = (r'^"ConnectMultiplePorts"=dword:([0-9a-f]+)$' if suffix == "REG"
           else r'^\s+ConnectMultiplePorts = REG_DWORD 0x([0-9a-f]+)$')
    values = re.findall(row, section[1], re.M)
    if len(values) != 1:
        raise SystemExit(f"{name}: malformed manual class row in {suffix}")
    return "4", int(values[0], 16).to_bytes(4, "little").hex()


def compiled_parity(output):
    parameters = {}
    for line in output.splitlines():
        if line.startswith("PARAM "):
            _, os_row, key, name, *payload = line.split()
            target = (int(os_row), key, name)
            if target in parameters:
                raise SystemExit(f"Duplicate Parameters row {target}")
            parameters[target] = tuple(payload)
    rows = {}
    for line in output.splitlines():
        if line.startswith("PARITY "):
            _, os_row, service, *payload = line.split()
            key = int(os_row), service
            if key in rows:
                raise SystemExit(f"Duplicate parity row {key}")
            rows[key] = tuple(payload)
    for service in ("RDCPS2", "RDCSMB", "RDCHIDI"):
        expected = {}
        for suffix in ("INI", "REG"):
            manual = (HERE.parent.parent / "inf" / f"{service}.{suffix}").read_text("ascii")
            expected[suffix] = ("256", service_payload(manual, service, suffix).hex(),
                                *class_payload(manual, "Kbdclass", suffix),
                                *class_payload(manual, "Mouclass", suffix))
        for os_row in range(1, 5):
            suffix = "REG" if os_row == 4 else "INI"
            payload = expected[suffix] if os_row != 1 else (*expected[suffix][:2], "0", "-", "0", "-")
            if (os_row, service) not in rows:
                raise SystemExit(f"{service}: missing compiled payload on OS row {os_row}")
            if rows.pop((os_row, service)) != payload:
                raise SystemExit(f"{service}: compiled service or class payload differs on OS row {os_row}")
            manual = (HERE.parent.parent / "inf" / f"{service}.{suffix}").read_text("ascii")
            section = re.search(rf"\\Services\\{service}\\Parameters\]?\n(.*?)(?=\n\[|\n\\|\Z)",
                                manual, re.S)[1]
            pattern = (r'^"(\w+)"=dword:([0-9a-f]+)$' if suffix == "REG" else
                       r"^\s+(\w+)\s*=\s*REG_DWORD\s+0x([0-9a-f]+)$")
            for name, value in re.findall(pattern, section, re.M):
                target = (os_row, rf"Services\{service}\Parameters", name)
                # The fixture has no PS/2 keyboard that serves: NT 3.1 keeps
                # RDCHIDI's keyboard port off there.
                if (os_row, service, name) == (1, "RDCHIDI", "DisableKeyboard"):
                    value = "1"
                encoded = int(value, 16).to_bytes(4, "little").hex()
                if parameters.pop(target, None) != ("4", encoded, "4", encoded):
                    raise SystemExit(f"{target}: compiled Parameters payload differs")
    if parameters:
        raise SystemExit("Unexpected compiled Parameters rows")
    if rows:
        raise SystemExit("Unexpected compiled parity rows")
    manual = (HERE.parent.parent / "inf" / "RDCHIDI.INI").read_text("ascii")
    bad_dependency, changes = re.subn(r"^(\s+)(ErrorControl = .+)$",
                                      r'\1\2\n\1DependOnService = REG_SZ "plati2c"', manual, flags=re.M)
    if changes != 1:
        raise SystemExit("Expected one RDCHIDI INI dependency mutation")
    try:
        service_payload(bad_dependency, "RDCHIDI", "INI")
    except SystemExit as failure:
        if "INI dependency must be REG_MULTI_SZ" not in str(failure):
            raise
    else:
        raise SystemExit("INI dependency type mutation was accepted")
    print("12 service and conditional class rows match the manual routes")
    print("Rejected RDCHIDI INI dependency type mutation")


PROVIDER_MUTATIONS = (
    ("accept an unrelated intended provider file image", "setupplan.c", "provider_verified_images",
     "if ((!durable && !setup_provider_images_match(s, step)) ||",
     "if ((0 && !setup_provider_images_match(s, step)) ||",
     "start().reason == REASON_REQUEST && fake.writes == writes"),
    ("accept an unrelated worker image", "setupplan.c", "provider_verified_images",
     "(!durable && !setup_provider_images_match(s, step)) ||\n                (step->retirement",
     "(0 && !setup_provider_images_match(s, step)) ||\n                (step->retirement",
     "start().reason == REASON_REQUEST && fake.writes == writes"),
    ("ignore source observations in image qualification", "setupapply.c", "provider_verified_images",
     "if ((source && !setup_provider_images_match(source, s)) ||",
     "if ((source && !source) ||",
     "start().reason == REASON_EVIDENCE && fake.writes == writes"),
    ("forget the pending SCM cancel", "setupapply.c", "provider_cancel_pending_delete",
     "cancel |= j.scm_cancel != 0;", "cancel |= 0;",
     "r.code == EXIT_PENDING && r.recover_own && !state(service)"),
    ("admit incomplete uninstall membership", "setupapply.c", "provider_uninstall_membership",
     "if (!uninstall_membership(a, &w->inventory))", "if (0)",
     "start().code == EXIT_REFUSED && fake.writes == writes"),
    ("accept saved uninstall children without their committed originals", "setupapply.c",
     "provider_saved_uninstall_original",
     "base->checksum != a->base_digest || !uninstall_membership(plan, base)",
     "base->checksum != a->base_digest",
     "reason == REASON_RECORD && !stamp.sequence"),
    ("omit fresh provider object predicates", "setupplan.c", "provider_fresh_predicates",
     "if (!durable && !setup_provider_predicates_match(s, &r->objects[rule],",
     "if (0 && !setup_provider_predicates_match(s, &r->objects[rule],",
     "!setup_provider_plan_valid(&sys, &plan)"),
    ("omit runtime provider object predicates", "setupapply.c", "provider_runtime_predicates",
     "!setup_provider_predicates_match(&fresh, &r->objects[i],",
     "!setup_provider_predicates_match(&fresh, &r->objects[0],",
     "r.code == EXIT_FAILED && r.reason == REASON_EVIDENCE && r.recover_own"),
    ("classify a late guard denial as a refusal", "setupapply.c", "provider_runtime_predicates",
     "if (pending && (j->cursor || j->reverse_end) &&",
     "if (0 && pending && (j->cursor || j->reverse_end) &&",
     "r.code == EXIT_FAILED && r.reason == REASON_EVIDENCE && r.recover_own"),
    ("ignore the independently admitted peer row", "setupapply.c", "provider_reload_membership",
     "setup_provider_bound(&w->facts, row, &g->provider) &&",
     "(peer || setup_provider_bound(&w->facts, row, &g->provider)) &&",
     '"FIXTURE", 1) == PORT_FAILURE'),
    ("retire the worker before arming independent continuation", "setupapply.c",
     "provider_registration_commit_order",
     "p->arm_retirement(p->context, s->provider.owner, w->saved.transaction) != PORT_OK",
     "0",
     "retirement_entry_generation == retirement_generation"),
    ("require released component bits to clean up a recorded claim", "setupplan.c",
     "provider_claim_dependency",
     "membership = e->claim_components;",
     "membership = req->previous;",
     "plan.result == EXIT_DONE && plan.count == 1"),
    ("ignore a full cleanup owner list", "setupapply.c", "cleanup_owner_capacity",
     "if (e->flags & ENTRY_CLEANUP_OVERFLOW)\n                return REASON_CAPACITY;\n            if (e->flags & ENTRY_SHARED)",
     "if (e->flags & ENTRY_SHARED)",
     "start().reason == REASON_CAPACITY && fake.writes == writes"),
    ("silently drop cleanup notices at total capacity", "setupapply.c", "cleanup_total_capacity",
     "if (r->cleanup_count == SETUP_LIMIT)\n        return REASON_CAPACITY;",
     "if (r->cleanup_count == SETUP_LIMIT)\n        return REASON_NONE;",
     "r.reason == REASON_CAPACITY && fake.writes == writes"),
    ("treat an unexpected prompt as an ordinary bad write", "setupapply.c",
     "provider_unexpected_prompt",
     "if (written == PORT_PROMPT)\n        return PROMPTED;",
     "if (written == PORT_PROMPT)\n        return BAD;",
     "r.code == EXIT_FAILED && r.recover_own"),

    ("retire the worker before generation publication", "setupapply.c", "provider_registration_commit_order",
     "return key_retirement(s) || identity_retirement(s) ||\n"
     "           (s->action == STEP_PROVIDER_REGISTRATION && s->retirement);",
     "return key_retirement(s) || identity_retirement(s);",
     "header.generation == retirement_generation"),

    ("admit publication without an association port", "setupapply.c", "provider_package_association",
     "step->object.kind == OBJ_PACKAGE &&\n            !p->targets->inf.association",
     "step->object.kind == OBJ_DEVICE &&\n            !p->targets->inf.association",
     "r.code == EXIT_REFUSED && r.reason == REASON_UNQUALIFIED"),
    ("discard the returned package association", "setupapply.c", "provider_package_association",
     "p->targets->inf.association(p->targets->context, &e->object, e->oem_name,",
     "p->targets->inf.association(p->targets->context, &e->object, e->object.value,",
     "start().code == EXIT_DONE && installed()"),

    ("tie record loading to live row qualification", "setupplan.c", "provider_reload_held_row",
     "!(durable && reason == REASON_UNQUALIFIED)", "!(durable && reason == REASON_NONE)",
     "setup_inspect(&apply, &work, &stamp).code == EXIT_PENDING && stamp.sequence"),
    ("tie record loading to current source identity", "setupplan.c", "provider_reload_held_row",
     "(!durable && (p->manifest != s->provider->identity || p->source != s->provider->source))",
     "(p->manifest != s->provider->identity || p->source != s->provider->source)",
     "setup_inspect(&apply, &work, &stamp).code == EXIT_PENDING && stamp.sequence"),

    ("treat an unobserved peer namespace as idle", "setupapply.c", "provider_requires_peer_port",
     "return s->provider ? PORT_FAILURE : PORT_OK;", "return PORT_OK;",
     "r.code == EXIT_REFUSED && r.reason == REASON_RECORD && !private_writes"),
    ("accept unassigned peer generation bits", "setupapply.c", "provider_reload_membership",
     "bits = g->provider.owner[0] ? g->provider.offered :", "bits = g->provider.owner[0] ? CMP_PROVIDER_MASK :",
     '"FIXTURE", 1) == PORT_FAILURE'),
    ("only report one publisher cleanup command", "setupapply.c", "provider_shared_package",
     "n < SETUP_RELATED_LIMIT && e->peer_cleanup_owner[n][0]", "n < 1 && e->peer_cleanup_owner[n][0]",
     "r.cleanup_count == 2"),

    ("allow zero progress version", "setupapply.c", "provider_zero_progress",
     "else\n        return PORT_FAILURE;\n    if (read == PORT_OK)",
     "else\n        return q->version ? PORT_FAILURE : PORT_CONFLICT;\n    if (read == PORT_OK)",
     "setup_inspect(&apply, &work, &stamp).reason == REASON_RECORD"),
    ("ignore PLAN-only bootstrap", "setupapply.c", "provider_plan_only_bootstrap",
     "if (!journal_present && !headers_present && !w->facts.identity &&",
     "if (journal_present && !headers_present && !w->facts.identity &&",
     "owner ? \"FIXTURE\" : \"\", 1) == PORT_PENDING"),
    ("discard a staged WinHID PLAN on resume", "setupapply.c", "provider_plan_only_bootstrap",
     "if (continuing && !cancel) {", "if (continuing && !cancel && a.provider.owner[0]) {",
     "r.code == EXIT_RESTART && state(&stock_port) == 4"),
    ("skip WinHID bootstrap revalidation", "setupapply.c", "provider_plan_only_bootstrap",
     "if (!ok(p->revalidate(p->context, &a, 0)))",
     "if (a.provider.owner[0] && !ok(p->revalidate(p->context, &a, 0)))",
     "r.code == EXIT_REFUSED && r.reason == REASON_STALE && r.recover_own"),
    ("require controller evidence during WDM recovery", "setupapply.c", "provider_wdm_missing_controller",
     "(forward && !setup_provider_selector_match(&fresh, &r->objects[i]))",
     "((forward || inverse) && !setup_provider_selector_match(&fresh, &r->objects[i]))",
     "r.reason == REASON_RECOVERY && !state(target)"),
    ("require controller evidence during WDM removal effects", "setupapply.c", "provider_wdm_missing_controller",
     "(forward && !setup_provider_selector_match(&fresh, &r->objects[i]))",
     "(!inverse && !setup_provider_selector_match(&fresh, &r->objects[i]))",
     "start().code == EXIT_DONE && !state(target)"),
    ("require controller evidence when planning WDM removal", "setupplan.c", "provider_wdm_missing_controller",
     "if (!removal && !setup_provider_selector_match(s, o)) {",
     "if (!setup_provider_selector_match(s, o)) {", "plan.count && plan.reason == REASON_NONE"),
    ("require controller evidence when admitting WDM removal", "setupplan.c", "provider_wdm_missing_controller",
     "if (!durable && p->request.operation != SETUP_UNINSTALL &&\n"
     "            !setup_provider_selector_match(s, &r->objects[rule]))",
     "if (!durable && !setup_provider_selector_match(s, &r->objects[rule]))",
     "start().code == EXIT_DONE && !state(target)"),
    ("skip controller evidence when planning WDM install", "setupplan.c", "provider_wdm_missing_controller",
     "if (!removal && !setup_provider_selector_match(s, o)) {",
     "if (removal && !setup_provider_selector_match(s, o)) {", "plan.reason == REASON_EVIDENCE"),
    ("skip controller evidence during WDM install effects", "setupapply.c", "provider_wdm_missing_controller",
     "            (forward && !setup_provider_selector_match(&fresh, &r->objects[i])) ||\n",
     "", "r.reason == REASON_EVIDENCE && !state(target) && !work.inventory.generation"),
    ("allow the reserved WinHID namespace", "setupplan.c", "provider_path_aliases",
     " || provider_equal(id, \"WINHID\")", "",
     "!setup_provider_directory(\"C:\\\\WINNT\", \"wInHiD\", path)"),
    ("allow reserved filesystem components", "setupplan.c", "provider_path_aliases",
     "return n && !dos_reserved(name - n, n) && name[-1]",
     "return n && name[-1]", "setup_provider_row(&sys, &selected) == REASON_REQUEST"),
    ("ignore cross-rule related scope", "setupplan.c", "provider_conflicting_rules",
     "for (j = 0; j < i; ++j) {\n            const struct setup_provider_object *prior",
     "for (j = i; j < i; ++j) {\n            const struct setup_provider_object *prior",
     "setup_provider_row(&sys, &selected) == REASON_REQUEST"),
    ("admit a missing install effect", "setupplan.c", "provider_apply_membership",
     "if (!seen[i])", "if (!seen[i] && p->count)", "!setup_provider_plan_valid(&sys, &plan)"),
    ("admit a missing registration step", "setupplan.c", "provider_apply_membership",
     "if (s->provider_registration && !registered)",
     "if (s->provider_registration && !registered && !p->count)",
     "!setup_provider_plan_valid(&sys, &plan)"),
    ("accept a peer row containing spaces", "setupplan.c", "provider_reload_membership",
     "provider_token(binding->row, sizeof(binding->row)) &&", "binding->row[0] &&",
     '!setup_provider_binding_valid(&g->provider, "FIXTURE")'),
    ("ignore committed provider membership", "setupapply.c", "provider_reload_membership",
     "(g->provider.owner[0] &&\n             !setup_provider_entry_valid",
     "(!g->provider.owner[0] &&\n             !setup_provider_entry_valid",
     "setup_inspect(&apply, &work, &stamp).reason == REASON_RECORD"),
    ("lose late child refusal after inverse", "setupapply.c", "provider_late_child_status",
     "struct setup_result done = denied == REASON_NONE ?",
     "struct setup_result done = denied != REASON_NONE ?",
     "r.code == (i == 2 ? EXIT_FAILED : EXIT_REFUSED) && r.reason == reasons[i]"),
    ("accept a mismatched Add/Remove command", "setupplan.c", "provider_registration_children",
     "!same(&image.uninstall, command) ||", "!known(command) ||",
     "plan.reason == REASON_REQUEST && !private_writes"),
    ("accept foreign security changes", "setupplan.c", "provider_registration_children",
     " && image.security == original.security", "",
     "plan.reason == REASON_REQUEST && !private_writes"),
    ("allow unqualified continuation retirement", "setupplan.c", "provider_registration_children",
     "if (removal && !p->sys->provider_retirement_ready)", "if (removal && !p->sys)",
     "plan.reason == REASON_UNQUALIFIED && state(&source[1].object) == 41"),
    ("ignore a reference appearing after restart", "setupapply.c", "provider_cleanup_final_reference",
     "*denied = provider_final_check(p, &w->saved);",
     "*denied = provider_final_check(p, &w->saved) == REASON_OWNER ? REASON_NONE :\n"
     "                  provider_final_check(p, &w->saved);",
     "r.code == EXIT_FAILED && r.reason == REASON_OWNER && r.recover_own"),

    ("ignore peer pending at admission", "setupapply.c", "provider_cross_record_pending",
     "if (peer == PORT_PENDING)\n        return named_result(EXIT_PENDING, REASON_PENDING, owner, 0);",
     "if (0)\n        return named_result(EXIT_PENDING, REASON_PENDING, owner, 0);",
     "r.code == EXIT_PENDING && r.reason == REASON_PENDING"),
    ("ignore peer pending at continuation", "setupapply.c", "provider_cross_record_pending",
     "if (peer == PORT_PENDING &&\n        !(j->sequence && w->saved.version && r && r->cancel &&",
     "if (peer == PORT_PENDING && j->sequence &&\n        !(w->saved.version && r && r->cancel &&",
     "r.code == EXIT_PENDING && r.reason == REASON_PENDING"),
    ("ignore owner dependency at PLAN", "setupplan.c", "provider_owner_escape",
     "if (s->dependency_owner[0])", "if (s->dependency_owner[0] && !row)",
     "plan.result == EXIT_OWNER && plan.reason == REASON_OWNER"),
    ("use the WinHID bootstrap value for a provider", "setupapply.c", "provider_record_discovery",
     "if (!setup_record_identity(a->provider.owner, &id->object))",
     'if (!setup_record_identity("", &id->object))',
     "r.code == EXIT_RESTART && state(&id)"),
    ("fallback on a foreign progress version", "setupapply.c", "provider_durable_cuts",
     "else\n        return PORT_FAILURE;\n    if (read == PORT_OK)",
     "else\n        return PORT_CONFLICT;\n    if (read == PORT_OK)",
     "setup_inspect(&apply, &work, &stamp).reason == REASON_RECORD"),
    ("mask off wrong owner requests", "setupplan.c", "provider_owner_bits",
     "((r->selected | r->previous | s->recorded_components) & ~bits)",
     "(!row && ((r->selected | r->previous | s->recorded_components) & ~bits))",
     "r.code == EXIT_REFUSED && r.reason == REASON_REQUEST"),
    ("admit disabled platnt", "setupplan.c", "provider_disabled_platnt",
     "if (!s->platnt_absent || !s->platform_clear)",
     "if ((!row && !s->platnt_absent) || !s->platform_clear)",
     "plan.result == EXIT_OWNER && plan.reason == REASON_OWNER"),
    ("admit an older platform rule table", "setupplan.c", "provider_closed_rules",
     "m->rule_version != SETUP_PROVIDER_RULE_VERSION",
     "m->rule_version > SETUP_PROVIDER_RULE_VERSION",
     "plan.reason == REASON_REQUEST"),
    ("misclassify forbidden provider steps", "setupapply.c", "provider_forbidden_effects",
     "a->provider.owner[0] ? REASON_REQUEST : REASON_EVIDENCE",
     "REASON_EVIDENCE",
     "start().reason == REASON_REQUEST && fake.writes == writes && !private_writes"),
    ("allow supplied steps outside the controller row", "setupapply.c", "provider_forbidden_effects",
     """if (!setup_provider_plan_valid(s, a))
        return result(EXIT_REFUSED, REASON_REQUEST);
    if (a->provider.owner[0]) {""",
     """if (!setup_provider_plan_valid(s, a) && !a->provider.owner[0])
        return result(EXIT_REFUSED, REASON_REQUEST);
    if (a->provider.owner[0] && setup_provider_plan_valid(s, a)) {""",
     "start().reason == REASON_REQUEST && fake.writes == writes && !private_writes"),
    ("allow durable steps outside the controller row", "setupapply.c", "provider_forbidden_effects",
     "!setup_provider_plan_record_valid(&w->facts, plan) ||",
     "(!plan->provider.owner[0] && !setup_provider_plan_record_valid(&w->facts, plan)) ||",
     "setup_inspect(&apply, &work, &stamp).reason == REASON_RECORD && !stamp.sequence"),
    ("skip PLAN pairing", "setupplan.c", "provider_pairing",
     "s->provider->checks->validate(s->provider, r, s, out)",
     "(req->operation == SETUP_UNINSTALL ? s->provider->checks->validate(s->provider, r, s, out) : PROVIDER_OK)",
     "plan.result == EXIT_REFUSED && plan.reason == REASON_EVIDENCE"),
    ("skip lock-time pairing", "setupapply.c", "provider_pairing",
     "if (r != REASON_NONE)\n            return result(r == REASON_OWNER ? EXIT_OWNER : EXIT_REFUSED, r);",
     "if (r == REASON_REQUEST)\n            return result(EXIT_REFUSED, r);",
     "start().reason == REASON_EVIDENCE && !private_writes && fake.writes == writes"),
    ("release with the wrong live transport", "setupapply.c", "provider_pairing",
     "r->pairing && fresh.nt_i2c_live.transport != r->pairing",
     "r->pairing && fresh.nt_i2c_live.transport == PROVIDER_NO_TRANSPORT",
     "r.code == EXIT_REFUSED && r.reason == REASON_EVIDENCE"),
    ("skip the provider effect guard", "setupapply.c", "provider_guard_refusal",
     "fresh.provider->checks->guard(\n        fresh.provider, r, &fresh, s, inverse)",
     "(fresh.provider->checks->guard(fresh.provider, r, &fresh, s, inverse), PROVIDER_OK)",
     "r.code == EXIT_OWNER && r.reason == REASON_OWNER && fake.writes == writes"),
    ("skip the registration child guard", "setupapply.c", "provider_registration_children",
     "enum setup_reason reason = setup_provider_guard_child(p, s, k, inverse);",
     "enum setup_reason reason = (setup_provider_guard_child(p, s, k, inverse), REASON_NONE);",
     "child_forward == 3 && child_inverse == 1"),
    ("dispatch SCM configuration through the registry", "setupapply.c", "provider_scm_lifecycle",
     "t.write = p->services.configure;", "t.write = p->registry.write;",
     "fake.sc_live_calls && fake.sc_config_writes == 2"),
    ("dispatch a publication through the registry", "setupapply.c", "provider_shared_package",
     "t.write = p->inf.publish;", "t.write = p->registry.write;",
     "fake.inf_writes == 3"),
    ("discard a publisher cleanup claim", "setupplan.c", "provider_cleanup_claim",
     "step->entry_flags |= ENTRY_CLEANUP_CLAIM;", "step->entry_flags &= ~ENTRY_CLEANUP_CLAIM;",
     "r.code == EXIT_DONE && state(file) == 41 && r.retained != NULL"),

    ("treat a cleanup claim as a consumer", "setupapply.c", "provider_cleanup_claim",
     "if (!(e->flags & ENTRY_CLEANUP_CLAIM))\n                entry->flags",
     "if (1)\n                entry->flags",
     "!(consumer.flags & ENTRY_SHARED)"),

    ("require forward row predicates for inverse", "setupapply.c", "provider_review_guards",
     "reason == REASON_UNQUALIFIED && inverse && *row", "reason == REASON_UNQUALIFIED && !inverse && *row",
     "next_run(SETUP_INTERACTIVE).code == EXIT_FAILED"),
    ("remove a first worker without independent continuation", "setupapply.c",
     "provider_registration_inverse_cuts",
     "p->arm_retirement(p->context, a.provider.owner, w->saved.transaction) != PORT_OK",
     "0", "pending.code == EXIT_DONE"),
    ("use a partial inventory for effect guards", "setupapply.c", "provider_review_guards",
     "if (p->facts(p->context, &fresh) != PORT_OK || !fresh.inventory_complete)\n"
     "        return REASON_EVIDENCE;\n    reason = provider_effect_row(&fresh, &r, inverse);\n"
     "    if (reason != REASON_NONE)\n        return reason;\n    if (!setup_provider_bound(&fresh, r, &s->provider)",
     "if (p->facts(p->context, &fresh) != PORT_OK)\n"
     "        return REASON_EVIDENCE;\n    reason = provider_effect_row(&fresh, &r, inverse);\n"
     "    if (reason != REASON_NONE)\n        return reason;\n    if (!setup_provider_bound(&fresh, r, &s->provider)",
     "r.code == EXIT_FAILED && r.recover_own"),
    ("use a partial inventory for registration child guards", "setupapply.c", "provider_review_incomplete_hooks",
     "if (p->facts(p->context, &fresh) != PORT_OK || !fresh.inventory_complete)\n"
     "        return REASON_EVIDENCE;\n    reason = provider_effect_row(&fresh, &r, inverse);\n"
     "    if (reason != REASON_NONE)\n        return reason;\n    if (!fresh.provider_registration",
     "if (p->facts(p->context, &fresh) != PORT_OK)\n"
     "        return REASON_EVIDENCE;\n    reason = provider_effect_row(&fresh, &r, inverse);\n"
     "    if (reason != REASON_NONE)\n        return reason;\n    if (!fresh.provider_registration",
     "r.reason == REASON_EVIDENCE && child_forward == 1"),
    ("use a partial inventory for provider Verify", "setupapply.c", "provider_review_incomplete_hooks",
     "if (p->facts(p->context, &fresh) != PORT_OK || !fresh.inventory_complete)\n"
     "        return REASON_EVIDENCE;\n    reason = provider_effect_row(&fresh, &r, inverse);\n"
     "    if (reason != REASON_NONE)\n        return reason;\n    if (!setup_provider_bound(&fresh, r, &a->provider)",
     "if (p->facts(p->context, &fresh) != PORT_OK)\n"
     "        return REASON_EVIDENCE;\n    reason = provider_effect_row(&fresh, &r, inverse);\n"
     "    if (reason != REASON_NONE)\n        return reason;\n    if (!setup_provider_bound(&fresh, r, &a->provider)",
     "r.reason == REASON_EVIDENCE && !provider_verify_calls"),
    ("lose excess independent cleanup owners", "setupapply.c", "cleanup_owner_capacity",
     "entry->flags |= ENTRY_CLEANUP_OVERFLOW;", "entry->flags |= 0;",
     "live[0].flags & ENTRY_CLEANUP_OVERFLOW"),
    ("lose forward direction from BOOTSTRAP", "setupapply.c", "provider_review_preparation",
     "continuing = 0;\n        }\n        if (identity", "continuing = 1;\n        }\n        if (identity",
     "r.code == EXIT_RESTART"),
    ("skip fresh candidate in BOOTSTRAP", "setupapply.c", "provider_review_preparation",
     "reason = provider_start_check(p, &a, &fresh);",
     "reason = (provider_start_check(p, &a, &fresh), REASON_NONE);",
     "r.code == EXIT_REFUSED && r.reason == REASON_EVIDENCE"),
    ("ignore the independently verified source path", "setupplan.c", "provider_review_payloads",
     "if (!provider_source_path(s, source, o->primary.source_path) ||",
     "if (!source ||", "plan.reason == REASON_SOURCE"),
    ("ignore independently observed WDM catalog", "setupplan.c", "provider_review_payloads",
     "match->catalog == o->catalog", "match->catalog != 0", "plan.reason == REASON_EVIDENCE"),
    ("ignore independently observed WDM section", "setupplan.c", "provider_review_payloads",
     "provider_equal(match->inf_section, o->inf_section)", "match->inf_section[0]", "plan.reason == REASON_EVIDENCE"),
    ("admit a non-controller WDM instance", "setupplan.c", "provider_review_payloads",
     "return match && match->controller &&", "return match &&", "plan.reason == REASON_EVIDENCE"),
    ("drop the owner on late refusal", "setupapply.c", "provider_review_guards",
     "if (p->facts(p->context, &fresh) == PORT_OK && fresh.dependency_owner[0])",
     "if (p->facts(p->context, &fresh) == PORT_OK && !fresh.dependency_owner[0])",
     "r.code == EXIT_FAILED && r.reason == REASON_OWNER && r.recover_own"),
    ("verify device boot using configured binding alone", "setupapply.c", "inf_apply_effective_callback",
     "if (effective && flush) {", "if (0) {",
     "r.code == EXIT_PENDING && effective_reads && !work.inventory.generation"),
    ("verify provider boot without live readback", "setupapply.c", "provider_boot_readback",
     "if (s->provider.owner[0] && flush) {", "if (0) {",
     "r.code == EXIT_PENDING && !work.inventory.generation"),

)


def reject_provider_mutation(build, planner, apply, mutation):
    name, file, fixture, before, after, assertion = mutation
    original = (HERE.parent / file).read_text(encoding="ascii")
    if original.count(before) != 1:
        raise SystemExit(f"{name}: expected one provider mutation site")
    changed = build / "provider-mutant.c"
    changed.write_text(original.replace(before, after), encoding="ascii")
    fixture_arg = "registration-inverse" if fixture == "provider_registration_inverse_cuts" else None
    reading = run(build, changed if file == planner.name else planner,
                  changed if file == apply.name else apply, focused=True, fixture_arg=fixture_arg,
                  mutant=name)
    if reading.returncode != 1 or not any(
        line.startswith(f"FAIL fixture {fixture} line ") and assertion in line
        for line in reading.stdout.splitlines()
    ):
        raise SystemExit(f"{name}: missing failure for {assertion} (exit {reading.returncode})"
                         f"\n{reading.stdout}{reading.stderr}")
    return f"Rejected {name} in {fixture}"


def reject_provider_mutations(build, planner, apply):
    side_by_side(build, PROVIDER_MUTATIONS, lambda folder, mutation: print(
        reject_provider_mutation(folder, planner, apply, mutation)))
    print(f"{len(PROVIDER_MUTATIONS)} provider mutations rejected", flush=True)


def run_legacy_exact(build):
    build = build / "legacy-exact"
    build.mkdir()
    run_registry_ports(build, legacy_only=True)
    run_restart_fixtures(build, legacy_only=True)
    side_by_side(build, LEGACY_RELEASE_MUTATIONS, lambda folder, mutation: run_restart_fixtures(
        folder, legacy_only=True, mutation=mutation))
    side_by_side(build, (None,) + tuple(LEGACY_EXACT_MUTATIONS), lambda folder, mutation: run_real_facts(
        folder, mutation=mutation, takeover="legacy-exact"))


def run_recorded(build, only=""):
    """Whole PCs through the product's own fact adapter, without a hook."""
    if not any(only in mutation[0] for mutation in RECORDED_MUTATIONS):
        raise SystemExit(f"--recorded: no planted fault is named {only}")
    build = build / "recorded"
    build.mkdir()
    side_by_side(build, (None,) + tuple(m for m in RECORDED_MUTATIONS if only in m[0]),
                 lambda folder, mutation: run_real_facts(folder, mutation=mutation, takeover="recorded"))


REC_REASON = "the PS/2 driver is admitted or refused for the right reason"
RECORDED_MUTATIONS = (
    ("port maps never read", "recorded stock PC on NT row 4: " + REC_REASON,
     "            out->read = 1;\n", ""),
    ("port maps always read", "recorded unread keyboard map on NT row 4: " + REC_REASON,
     "    clear(out, sizeof(*out));\n    for (i = 0; list", "    clear(out, sizeof(*out));\n    out->read = 1;\n    for (i = 0; list"),
    ("unread pointer map accepted", "recorded unread pointer map on NT row 4: " + REC_REASON,
     "    if (!keyboard.read || !pointer.read)\n", "    if (!keyboard.read)\n"),
    ("any keyboard port taken for i8042prt's", "recorded keyboard of another driver only on NT row 4: " + REC_REASON,
     'if (same_text(owner, "i8042prt"))', "if (owner[0])"),
    ("i8042prt's ports taken for another driver's", "recorded stock PC on NT row 4: " + REC_REASON,
     'if (same_text(owner, "i8042prt"))', 'if (same_text(owner, "i8042"))'),
    ("path without a final NUL refused", "recorded stock PC on NT row 4: " + REC_REASON,
     "            item.live.length > SETUP_DATA)\n            return;\n        /* The data",
     "            item.live.length > SETUP_DATA || item.live.bytes[item.live.length - 1])\n            return;\n        /* The data"),
    ("RDCPS2 refused beside an I2C keyboard on NT 3.1",
     "recorded live I2C keyboard on NT row 1: the plan follows the reading",
     "        if (!s->class_safe)\n",
     "        if (!s->class_safe || (s->os == OS_NT31 && s->nt31_i2c_keyboard))\n", "setupplan.c"),
    ("I2C keyboard port off beside a PS/2 keyboard on NT 3.1",
     "recorded PC without an I2C bus driver on NT row 1: the I2C keyboard port stays beside the PS/2 keyboard",
     "p->sys->os == OS_NT31 && !p->sys->independent_input &&\n",
     "p->sys->os == OS_NT31 &&\n", "setupplan.c"),
    ("I2C keyboard port on without a PS/2 keyboard on NT 3.1",
     "recorded NT 3.1 PC without port maps on NT row 1: the I2C keyboard port is switched off",
     "    if (s->os == OS_NT31 && real_ps2_keyboard_gone(&keyboard))\n",
     "    if (0 && real_ps2_keyboard_gone(&keyboard))\n"),
    ("class row left single for I2C alone on NT 3.1",
     "recorded NT 3.1 PC taking I2C alone on NT row 1: the I2C keyboard port is on and the class reads both",
     "    s->keyboard_additional |= CMP_PS2 | CMP_HIDI;\n",
     "    s->keyboard_additional |= CMP_PS2;\n"),
    ("second keyboard refused on NT 3.1", "recorded PC with hosted HID ports on NT row 1: " + REC_REASON,
     "    if (!keyboard.read || !pointer.read)\n",
     "    if (s->os == OS_NT31 && keyboard.other)\n        s->ps2_refusal = PS2_STOCK_NOT_SERVING;\n"
     "    if (!keyboard.read || !pointer.read)\n"),
    ("class rows taken from an installed USB driver", "recorded USB installed later, device out on NT row 4: the class rows return unless another driver's port needs them",
     "    usb = usb_installed(p);\n", "    usb = 0;\n"),
    ("class rows always safe", "recorded unread class row on NT row 4: " + REC_REASON,
     '    s->class_safe = class_row(p, "Services\\\\Kbdclass\\\\Parameters") &&\n'
     '                    class_row(p, "Services\\\\Mouclass\\\\Parameters");\n', "    s->class_safe = 1;\n"),
    ("absent class row refused", "recorded stock PC on NT row 2: " + REC_REASON,
     "(value.presence == STATE_ABSENT || dword(&value, &number))", "dword(&value, &number)"),
    ("settings always shipped", "recorded RDCPS2 switched off on NT row 4: " + REC_REASON,
     "    return 1;\n}\n\nstatic int class_row", "    return 1;\n}\n#define serving_setting(p, n, v) 1\n\nstatic int class_row"),
    ("kept settings overlooked", "recorded kept setting without the mouse on NT row 4: " + REC_REASON,
     '"Services\\\\RDCPS2\\\\Parameters", RETAINED "RDCPS2" };\n    struct setup_snapshot value;\n    unsigned long number;',
     '"Services\\\\RDCPS2\\\\Parameters" };\n    struct setup_snapshot value;\n    unsigned long number;'),
    ("absent settings refused", "recorded stock PC on NT row 4: " + REC_REASON,
     "(value.presence != STATE_ABSENT && (!dword(&value, &number) || (number != 0) != on))",
     "!dword(&value, &number) || (number != 0) != on"),
    ("stock images never checked", "recorded missing i8042prt.sys on NT row 4: " + REC_REASON,
     "    return image && observe(s, entries, p, OBJ_FILE, image, \"\") == STATE_PRESENT;\n}\n\n/* RDCPS2 must",
     "    return image != NULL;\n}\n\n/* RDCPS2 must"),
    ("stopped stock driver admitted", "recorded i8042prt disabled on NT row 4: " + REC_REASON,
     "    else if (!keyboard.stock || !s->stock_ports || !boot_start(s, entries, \"i8042prt\") ||\n"
     "             !boot_start(s, entries, \"Kbdclass\") || !boot_start(s, entries, \"Mouclass\"))", "    else if (0)"),
    ("i8042prt started by hand admitted", "recorded i8042prt started by hand on NT row 4: " + REC_REASON,
     '!boot_start(s, entries, "i8042prt") ||', "0 ||"),
    ("running Mouclass demanded without a pointer", "recorded PC without a pointer on NT row 4: " + REC_REASON,
     "(running & 0x60UL) == 0x60UL &&\n                     enabled(&start[5])",
     "(running & 0xe0UL) == 0xe0UL &&\n                     enabled(&start[5])"),
    ("removal asks for a running i8042prt", "recorded stock PC on NT row 4: the uninstall is planned",
     "    if (taken) {\n", "    if (0 && taken) {\n"),
    ("service route not exact", "recorded stock PC on NT row 4: the plan follows the reading",
     "            s->fact_exact_routes |= 1U << OBJ_SERVICE;\n", "            ;\n", "setupreal.c"),
    ("service write set refused", "recorded stock PC on NT row 4: the plan follows the reading",
     'step->component == CMP_PS2 &&', 'step->component == CMP_SMB &&', "setupreal.c"),
    ("owner writes held", "recorded stock PC on NT row 4: the install asks for a restart",
     "        status = ps2_guard(p, step, inverse);\n", "        status = PORT_PENDING;\n"),
    ("i8042prt disabled behind nothing", "recorded guard: i8042prt stays while RDCPS2 cannot start",
     "        return real_decode_service(&live, &service) && service.start <= 3 &&\n"
     "               file.presence == STATE_PRESENT ? PORT_OK : PORT_CONFLICT;", "        (void)service;\n        return PORT_OK;"),
    ("SMBus offered to every pad", "recorded stock PC on NT row 4: a pad without an SMBus side",
     "if (s->smbus_asked && smbus)", "if (s->smbus_asked)"),
    ("missing I2C bus driver overlooked", "recorded SMBus touch pad on NT row 4: the first install leaves",
     "    if (!i2c_bus)\n", "    if (0 && !i2c_bus)\n"),
    ("SMBus owner writes held", "recorded SMBus touch pad on NT row 4: RDCSMB is enabled beside",
     "step->ownership && step->component == CMP_SMB) {", "0) {"),
    ("SMBus driver kept off by its service route", "recorded SMBus touch pad on NT row 4: the SMBus driver is planned",
     "                (step->component == CMP_SMB && ", "                (0 && ", "setupreal.c"),
    ("I2C held after the PS/2 switch", "recorded PC with an I2C bus driver on NT row 4: the install only asks",
     "                                (real_decode_service(&live, &service) && service.start <= 1));", "                                0);"),
    ("I2C driver kept off by its service route", "recorded PC with an I2C bus driver on NT row 4: both drivers are planned",
     "                (step->component == CMP_HIDI && ", "                (0 && ", "setupreal.c"),
    ("running SMBus and I2C images hold their removal", "recorded SMBus touch pad on NT row 4: one uninstall plans both",
     "(p->sys->recorded_components & drivers[i].bit) &&", "(p->sys->recorded_components & drivers[i].bit & CMP_PS2) &&",
     "setupplan.c"),
    ("missing I2C bus holds the removal", "recorded PC with an I2C bus driver on NT row 4: one uninstall plans both",
     '    s->i2c_input = object(OBJ_DEVICE, "PLATI2C\\\\HID", "");\n    if (!i2c_bus)', "    if (!i2c_bus)"),
    ("hosted touch without its class row", "recorded stock PC on NT row 4: hosted touch gets",
     "CMP_HOSTED | CMP_TOUCHPAD;\n    }\n", "CMP_TOUCHPAD;\n    }\n"),
    ("PS/2 service registered after the class rows", "recorded driver that does not serve on NT row 4: i8042prt gets",
     "staged && (phase & START_STAGE)", "staged && (phase & (d->bit == CMP_PS2 ? START_ENABLE : START_STAGE))", "setupplan.c"),
    ("I2C service registered after the PS/2 switch", "recorded I2C driver beside one that does not serve on NT row 4: the ports go back",
     "            start_driver(p, &drivers[i], START_STAGE);",
     "            start_driver(p, &drivers[i], drivers[i].bit == CMP_HIDI ? 0U : START_STAGE);", "setupplan.c"),
    ("bus driver kept off by its service route", "PC without an I2C bus driver on NT row 4: the bus driver is planned",
     " ||\n                                                 !lstrcmpiA(step->object.name, SETUP_BUS_NAME))", ")", "setupreal.c"),
    ("bus driver kept off by the service port", "PC without an I2C bus driver on NT row 4: the bus driver is planned",
     " || !lstrcmpiA(object->name, SETUP_BUS_NAME))", ")", "portscm.c"),
    ("second keyboard port on NT 3.1 without a PS/2 keyboard",
     "recorded NT 3.1 PC without port maps on NT row 1: the I2C keyboard port is switched off",
     "            shipped = dword(1);\n            use_saved = 0;", "            shipped = dword(0);\n            use_saved = 0;", "setupplan.c"),
    ("bus driver not seen as planned", "PC without an I2C bus driver on NT row 4: one run registers both",
     "    state.i2c_bus_planned = plans_bus(plan);\n", ""),
    ("bus driver registered but not usable", "PC without an I2C bus driver on NT row 4: one run registers both",
     "s->i2c_bus_ready || (state.i2c_bus_planned && s->i2c_bus_staged)", "s->i2c_bus_ready"),
    ("platform Setup record overlooked", "PC with the platform Setup's record on NT row 4: Setup writes no",
     "s->base_before_pointer && !s->platform_setup && bus &&", "s->base_before_pointer && bus &&"),
    ("unread platform Setup record taken for none", "PC with the platform Setup's record on NT row 4: Setup writes no",
     "sizeof(name)) != PORT_NO_CHANGE", "sizeof(name)) == PORT_OK"),
    ("foreign bus registration replaced", "PC with a stopped bus driver on NT row 4: another registration",
     "(((absent & (1UL << 1)) && config[1].presence == STATE_ABSENT &&\n"
     "                         start[1].presence == STATE_ABSENT) ||", "(bus_file.name[0] ||"),
    ("changed bus file held against I2C", "PC with a bus driver changed since the install on NT row 4: a running changed one",
     "(as_recorded(bus) && as_recorded(add(s, entries, &bus_file)))",
     "(as_recorded(bus) && bus_file.name[0])"),
    ("bus driver of this Setup not offered again", "PC without an I2C bus driver on NT row 4: the removal takes",
     "           (s->flags & (ENTRY_OWNED | ENTRY_SHARED)) == ENTRY_OWNED && s->owners == CMP_HIDI &&\n", "           0 &&\n", "setupplan.c"),
    ("changed bus driver removed", "PC with a bus driver changed since the install on NT row 4: the removal leaves",
     "same(&s->live, &s->installed) && same(&f->live, &f->installed)", "same(&s->live, &s->installed)", "setupplan.c"),
    ("platform Setup's bus driver removed", "PC with the platform Setup's record on NT row 4: the platform Setup keeps",
     "    return !p->sys->platform_setup && !bus_in_use(p) && s && f &&",
     "    return !bus_in_use(p) && s && f &&", "setupplan.c"),
    ("bus driver taken from a platform input driver",
     "PC with a platform input driver added by hand on NT row 4: the removal leaves",
     "    return !p->sys->platform_setup && !bus_in_use(p) && s && f &&",
     "    return !p->sys->platform_setup && s && f &&", "setupplan.c"),
    ("platform record made during the removal overlooked",
     "PC with a platform record made during the removal on NT row 4: the bus driver stays on",
     "        platform_setup(r, p))\n        return PORT_CONFLICT;", "        0)\n        return PORT_CONFLICT;"),
    ("late claim of the panel overlooked", "recorded guard: a late claim keeps the hosted entry off",
     "            if (fresh.hosted_claim[hosted - setup_hosted].name[0])\n                return PORT_CONFLICT;", "            ;"),
    ("late claim of a game pad overlooked", "recorded guard: a late claim keeps the hosted entry off",
     "fresh.hosted_claim[hosted - setup_hosted].name[0]", "fresh.hosted_claim[0].name[0]"),
    ("late claim of a found touch pad overlooked", "recorded guard: a late claim keeps the hosted entry off",
     "            hid_facts(r, p, SETUP_TPAD_KEY, &fresh.touchpad_ids, NULL);\n", ""),
    ("late unread claims overlooked", "recorded guard: a late claim keeps the hosted entry off",
     "            if (!fresh.hosted_claims_known)\n                return PORT_PENDING;", "            ;"),
    ("late claim holds the switch off", "recorded guard: a late claim keeps the hosted entry off",
     "              off == SERVICE_DISABLED)) {", "              off == 99)) {"),
    ("missing touch file refuses the package", "package without the touch drivers on NT row 4: the other drivers",
     "    if (ok && !used && required && (seen & common) == common) {",
     "    if (ok && !used && required && seen == required) {"),
    ("damaged driver file refuses the package", "package without the touch drivers on NT row 4: the other drivers",
     "                    else if (common & (1U << i))", "                    else if (i < 32)"),
    ("bus driver left running by the removal", "PC without an I2C bus driver on NT row 4: the uninstall switches both off",
     "    if (d->bit == CMP_HIDI && bus_removable(p)) {", "    if (0) {", "setupplan.c"),
    ("bus driver never enabled", "PC without an I2C bus driver on NT row 4: file, service off, bus driver on",
     "            struct setup_snapshot on = bus_service(1);", "            struct setup_snapshot on = bus_service(4);", "setupplan.c"),
    ("bus file not brought", "PC without an I2C bus driver on NT row 4: file, service off, bus driver on",
     "            payload(p, SETUP_BUS_IMAGE, CMP_HIDI);\n", "", "setupplan.c"),
    ("undone install not reported", "recorded driver that does not serve on NT row 4: the undone install",
     "        done.undone = 1;\n", "        ;\n", "setupapply.c"),
    ("RDCPS2 changed without i8042prt", "recorded guard: RDCPS2 changes only while i8042prt is enabled",
     "    return enabled(&live) ? PORT_OK : PORT_CONFLICT;\n}\n\nstatic int driver_loaded", "    return PORT_OK;\n}\n\nstatic int driver_loaded"),
    ("return of i8042prt held", "recorded guard: i8042prt can always come back",
     "        if (start <= 3)\n            return PORT_OK;\n        status = read_live(p, &rdc",
     "        status = read_live(p, &rdc"),
    ("pointer not asked for", "recorded stock PC on NT row 4: the check boot asks for the pointer there was",
     "        if (stock_switch && s->stock_pointer && out->count != before)", "        if (0)", "setupplan.c"),
    ("touch drivers cannot be switched on", "recorded guard: the touch drivers can be switched on and off",
     "step->ownership && touch_switch(step)) {", "step->ownership && 0) {"),
    ("any host value may be switched", "recorded guard: the touch drivers can be switched on and off",
     "        return same_text(step->object.value, \"Start\") || same_text(step->object.value, \"ImagePath\");",
     "        return 1;"),
    ("own serial port counted as another driver's", "recorded port owners: Setup's own serial port",
     "(ports->serial && !(recorded & CMP_SERIAL))", "ports->serial"),
    ("serial port registered by hand ignored", "recorded port owners: a serial port registered by hand",
     "(ports->serial && !(recorded & CMP_SERIAL))", "0"),
    ("shared class row restored", "recorded PC with hosted HID ports on NT row 4: the class rows return",
     "shared && start_value(current(p, &o), 1) ?", "0 && shared && start_value(current(p, &o), 1) ?", "setupplan.c"),
    ("loaded driver image blocks its removal", "recorded stock PC on NT row 4: the uninstall is planned",
     "p->sys->family == SETUP_NT34 && !p->sys->deferred_files && i <", "0 && i <", "setupplan.c"),
)


LKG_MUTATIONS = (
    ("lkg-failed-ignored", "LKG attributes the failed set",
     'select_number(p, "Failed")', 'select_number(p, "LastKnownGood")'),
    ("lkg-after-logon", "LKG attributes the failed set",
     "failed && failed != current &&",
     'failed && select_number(p, "LastKnownGood") == current &&'),
    ("lkg-registration-set-unbound", "ordinary reboot does not credit a foreign registration deletion",
     "int vanished = inverse && state.previous_control_set &&\n"
     "                               failed_control_set(p, control) == state.previous_control_set &&",
     "int vanished = inverse && failed_control_set(p, control) &&"),
    ("lkg-selection-ignored", "LKG requires matching Current",
     'select_number(p, "Current") == current', 'current != 0'),
    ("lkg-boot-ignored", "LKG requires a new boot before accepting absence",
     'w->facts.boot != a->plan.boot', 'w->facts.boot != 0', "setupapply.c"),
    ("lkg-foreign-accepted", "LKG refuses a changed foreign Start",
     "        if (!same(&live, &s->intended) && !same(&live, &s->inverse) &&\n"
     "            !same(&live, &s->first_original))\n"
     "            return BOOT_FAILED;",
     "        if (!known(&live))\n"
     "            return BOOT_FAILED;", "setupapply.c"),
    ("lkg-root-ignored", "LKG preserves a remaining service key and its foreign value",
     "        *undone = read == PORT_OK && key.presence == STATE_ABSENT;",
     "        *undone = read == PORT_OK;", "setupapply.c"),
    ("lkg-forward-verification", "LKG rolls back the vanished registration",
     'checked = j.phase == WAIT_FORWARD ? lkg_forward_images(p, w, &j, j.boundary - 1) : BOOT_OK;',
     'checked = BOOT_OK;', "setupapply.c"),
    ("lkg-forward-cut", "LKG rolls back after a cut before the restart checkpoint",
     'checked = lkg_forward_images(p, w, &j, applied);', 'checked = BOOT_OK;', "setupapply.c"),
    ("lkg-owner-registration", "LKG requires the previous owner's recorded state",
     "    if (got->presence == STATE_ABSENT && service_root(&s->object, &root) &&\n"
     "        rdc_registration(s, &root)) {",
     "    if (got->presence == STATE_ABSENT && service_root(&s->object, &root)) {",
     "setupapply.c"),
    ("lkg-owner-boot", "LKG verifies the stock handback after the inverse boot",
     "if (vanished && !owner_transition(w, &j, boundary))", "if (vanished)", "setupapply.c"),
    ("lkg-reverse-images", "LKG recovers an SCM service and stock Start",
     "            if (!undone && images == BOOT_OK)", "            if (images == BOOT_OK)",
     "setupapply.c"),
    ("lkg-reverse-pending", ("LKG reverse boot reads a pending service key before input verification",
                             "LKG reverse boot reads a failed service key before input verification"),
     "                if (read != PORT_OK)\n"
     "                    return read == PORT_PENDING ? BOOT_PENDING : BOOT_FAILED;\n"
     "            }\n"
     "            if (!undone",
     "                if (read != PORT_OK)\n"
     "                    undone = 0;\n"
     "            }\n"
     "            if (!undone", "setupapply.c"),
    ("lkg-read-failure", "LKG holds on unreadable evidence",
     "        if (read != PORT_OK)\n"
     "            return BOOT_FAILED;\n"
     "        if (!same(&live, &s->intended)",
     "        if (read != PORT_OK)\n"
     "            continue;\n"
     "        if (!same(&live, &s->intended)", "setupapply.c"),
    ("lkg-read-pending", "LKG holds on pending evidence",
     "            pending = 1;\n", "", "setupapply.c"),
    ("lkg-select-range", "LKG reads Select as a DWORD from 1 to 999",
     "number <= 999 ? number : 0", "number <= 1000 ? number : 0"),
    ("lkg-select-format", "LKG reads Select as a DWORD from 1 to 999",
     "dword(&snapshot, &number) && number <= 999",
     "(dword(&snapshot, &number) || (number = snapshot.bytes[0]) != 0) && number <= 999"),
    ("lkg-inverse-ignored", "LKG rolls back the vanished registration",
     'vanished = lkg_undone(p, w, s);', 'vanished = lkg_undone(p, w, s) && j.cursor == 0;',
     "setupapply.c"),
    ("lkg-image-guard", "LKG restores the preceding image",
     'if (!vanished &&', 'if ((!vanished || inverse) &&'),
    ("lkg-image-readback", "LKG restores the preceding image",
     'if (inverse && !activation && lkg_recovery(w)) {',
     'if (!inverse && !activation && lkg_recovery(w)) {', "setupapply.c"),
    ("lkg-inverse-verification", "LKG rolls back the vanished registration",
     "if (vanished && !owner_transition(w, &j, boundary))", "if (0)", "setupapply.c"),
)


def run_last_known_good(build):
    build = build / "last-known-good"
    build.mkdir()
    side_by_side(build, (None,) + tuple(LKG_MUTATIONS), lambda folder, mutation: run_real_facts(
        folder, mutation=mutation, takeover="last-known-good"))


SHELL_MUTATIONS = (
    ("shell route required", "shell exact plan", "setupplan.c",
     "    s = next(p, CMP_COMMON);\n    if (!s)\n        return;\n    s->object = o;",
     "    if (!(p->sys->exact_routes & (1U << OBJ_SHELL))) {\n"
     "        p->error = REASON_UNQUALIFIED;\n        return;\n    }\n"
     "    s = next(p, CMP_COMMON);\n    if (!s)\n        return;\n    s->object = o;"),
    ("shell failure stops apply", "shell create fails", "setupapply.c",
     "                j.observed[s->after] = apply_shell_item(p, w, s, 0);",
     "                j.observed[s->after] = apply_shell_item(p, w, s, 0);\n"
     "                if (j.observed[s->after] == SHELL_FAILED)\n                    goto failed;"),
    ("shell pending holds apply", "shell pending", "setupapply.c",
     "                j.observed[s->after] = apply_shell_item(p, w, s, 0);",
     "                j.observed[s->after] = apply_shell_item(p, w, s, 0);\n"
     "                if (j.observed[s->after] == SHELL_PENDING)\n"
     "                    return report(w, EXIT_PENDING, REASON_PENDING, &j, 0);"),
    ("missing shell item reported as failure", "shell missing on removal", "setupapply.c",
     "        (live.presence == STATE_ABSENT || same(&live, &s->intended)))",
     "        (live.presence == STATE_PRESENT && same(&live, &s->intended)))"),
    ("foreign shell item accepted", "shell foreign item", "setupplan.c",
     "                  *installed : absent;\n    s->inverse = s->expected;",
     "                  *installed : e && known(&e->live) ? e->live : absent;\n"
     "    s->inverse = s->expected;"),
    ("live shell replacement accepted for retirement", "shell replaced before removal", "setupplan.c",
     "                  *installed : absent;\n    s->inverse = s->expected;",
     "                  (retirement ? e->live : *installed) : absent;\n"
     "    s->inverse = s->expected;"),
    ("pending or failed shell retirement drops ownership", "shell retirement retry", "setupapply.c",
     "            (j && shell_retirement_held(s, j->observed[i])))",
     "            0)"),
    ("qualification conflict drops ownership", "shell qualification retry", "setupapply.c",
     "    if (effect != GOOD && !(effect == NOT_WRITTEN && shell_replaced(p, w, s)))",
     "    if (effect != GOOD && !(effect == NOT_WRITTEN))"),
    ("retry record removed while a shell item is held", "shell retirement retry", "setupapply.c",
     "            if (retry_record_step(s) && retry_held(&w->saved, &j)) {",
     "            if (0) {"),
    ("Add/Remove entry retired before the Program Manager item", "shell retry route order",
     "setupplan.c",
     "            unsigned order = equal(e->object.value, \"Uninstall RDC WinHID\") ? 2 :\n"
     "                             equal(e->object.name, ADD_REMOVE) ? 3 :",
     "            unsigned order = equal(e->object.value, \"Uninstall RDC WinHID\") ? 3 :\n"
     "                             equal(e->object.name, ADD_REMOVE) ? 2 :"),
    ("unresolved shell write not recorded", "shell pending published", "setupapply.c",
     "            if (!w->facts.simple_shell && !shell_intent(g, s, j->observed[i]))\n"
     "                return 0;",
     "            if (0)\n                return 0;"),
    ("simple shell write recorded as an ownership intent", "simple shell failure keeps drivers",
     "setupapply.c", "if (!w->facts.simple_shell && !shell_intent(g, s, j->observed[i]))",
     "if (!shell_intent(g, s, j->observed[i]))"),
    ("unresolved shell write claimed without readback", "shell pending published", "setupplan.c",
     "        return owned ? &e->old_default : NULL;\n    return &e->installed;",
     "        return owned ? &e->old_default : NULL;\n    return &e->live;"),
    ("shell item missing from the result", "shell pending published", "setupapply.c",
     "            t->shell_item = &s->object;", "            t->shell_item = NULL;"),
    ("absent read accepted before the route qualifies", "shell unqualified absent read",
     "setupapply.c",
     "    if (s->retirement && !(s->entry_flags & ENTRY_SHELL_INTENT) && qualify_set(p, s, 0) &&",
     "    if (s->retirement && !(s->entry_flags & ENTRY_SHELL_INTENT) &&"),
    ("absent read clears an unresolved write", "shell late publication", "setupapply.c",
     "    if (s->retirement && !(s->entry_flags & ENTRY_SHELL_INTENT) && qualify_set(p, s, 0) &&",
     "    if (s->retirement && qualify_set(p, s, 0) &&"),
    ("absent item retired without a superseding write", "shell update retry", "setupplan.c",
     "    s->expected = shell_intent(e) && e->live.presence == STATE_ABSENT ? absent :\n",
     "    s->expected = 0 ? absent :\n"),
    ("absent read taken as a replacement of an unresolved write", "shell update retry",
     "setupapply.c",
     "             (live.presence == STATE_ABSENT || same(&live, &e->installed) ||",
     "             (same(&live, &e->installed) ||"),
    ("unresolved update retry overwrites its recorded images", "shell update retry",
     "setupapply.c",
     "    if (e && (e->flags & ENTRY_SHELL_INTENT))\n        return 1;",
     "    if (0)\n        return 1;"),
    ("recorded write replaced by a new command", "shell update retry", "setupplan.c",
     "    s->intended = !retirement && shell_intent(e) ? e->installed : *desired;",
     "    s->intended = !retirement && shell_intent(e) && e->live.presence != STATE_PRESENT ?\n"
     "                  e->installed : *desired;"),
    ("unresolved write ended without the port settling it", "shell unsettled removal",
     "setupapply.c",
     "    if (((s->entry_flags & ENTRY_SHELL_INTENT) || resumed) && !shell_port_settled(p, s))\n"
     "        return SHELL_PENDING;",
     "    if (0)\n        return SHELL_PENDING;"),
    ("rollback accepts a shortcut readback before the cleanup pass", "shell rollback unqualified",
     "setupapply.c",
     "        if (shell_item_step(s) && !s->retirement && !p->simple_shell) {",
     "        if (shell_item_step(s) && !s->retirement && !p->simple_shell &&\n"
     "            !shell_port_settled(p, s)) {"),
    ("rollback checkpoints a restored shortcut before it is durable", "shell rollback not durable",
     "setupapply.c",
     "            if (!durable_same(p, &s->object, &s->inverse))\n                return WAITING;",
     "            if (0)\n                return WAITING;"),
    ("rollback closes before an outstanding shortcut settles", "shell rollback power cut",
     "setupapply.c",
     "        if (!shell_port_settled(p, s) || !qualify_set(p, s, 1) ||",
     "        if (!qualify_set(p, s, 1) ||"),
    ("rollback closes after a failed shortcut readback", "shell rollback unreadable",
     "setupapply.c",
     "            read_target(p, &s->object, &now) != PORT_OK || !known(&now))\n            return WAITING;",
     "            read_target(p, &s->object, &now) != PORT_OK || !known(&now))\n            continue;"),
    ("rollback closes after an incomplete shortcut removal", "shell rollback removal pending",
     "setupapply.c",
     "            if (replace(p, &s->object, &s->inverse, &s->intended) != GOOD)\n                return WAITING;",
     "            if (replace(p, &s->object, &s->inverse, &s->intended) != GOOD)\n                continue;"),
    ("interrupted first removal not settled on resume", "shell first removal power cut",
     "setupapply.c",
     "    if (((s->entry_flags & ENTRY_SHELL_INTENT) || resumed) && !shell_port_settled(p, s))",
     "    if ((s->entry_flags & ENTRY_SHELL_INTENT) && !shell_port_settled(p, s))"),
    ("interrupted shell item verified from readback on resume", "shell first removal power cut",
     "setupapply.c",
     "        shell_item_step(&a.steps[j.inflight - 1])) {", "        0) {"),
    ("held self-removal still queued", "shell retry through the installed Setup", "setupapply.c",
     "            if (retry_record_step(s) && retry_held(&w->saved, &j)) {",
     "            if (retry_record_step(s) && !s->final_deferred && retry_held(&w->saved, &j)) {"),
    ("held leftover Setup still released", "shell retry through the installed Setup",
     "setupapply.c",
     "            if (retry_record_step(s) && retry_held(&w->saved, &j)) {",
     "            if (retry_record_step(s) && s->action != STEP_INVENTORY &&\n"
     "                retry_held(&w->saved, &j)) {"),
    ("simple shell failure stops apply", "simple shell failure keeps drivers", "setupapply.c",
     "                    j.observed[s->after] = simple_shell_state(status);",
     "                    j.observed[s->after] = simple_shell_state(status);\n"
     "                    if (status == PORT_FAILURE)\n                        goto failed;"),
    ("simple shell work kind from the operation", "simple shell retirement follows the step",
     "setupapply.c", "s->retirement ? SHELL_LIST_REMOVE : SHELL_LIST_CREATE,",
     "a.request.operation == SETUP_UNINSTALL ? SHELL_LIST_REMOVE : SHELL_LIST_CREATE,"),
    ("simple shell list created without the transaction",
     "simple shell failed upgrade reverses only its additions", "setupapply.c",
     "SHELL_LIST_CREATE,\n                                             w->saved.transaction);",
     "SHELL_LIST_CREATE,\n                                             0);"),
    ("simple shell rollback leaves the list", "simple shell rollback removes the list", "setupapply.c",
     "enum setup_status status = p->simple_shell(p->context, &a, SHELL_LIST_REVERSE,\n"
     "                                                       w->saved.transaction);",
     "enum setup_status status = PORT_OK;"),
    ("simple shell interrupted list work not reversed",
     "simple shell failed upgrade reverses only its additions", "setupapply.c",
     "(j.observed[s->after] >= SHELL_ABSENT || j.observed[s->after] == STARTED) &&",
     "j.observed[s->after] >= SHELL_ABSENT &&"),
    ("simple shell list work not marked started",
     "simple shell failed upgrade reverses only its additions", "setupapply.c",
     "                    j.inflight = s->id;\n                    j.observed[s->after] = STARTED;\n"
     "                    if (!intent(p, w, &j))\n                        goto failed;\n"
     "                    status = p->simple_shell(",
     "                    status = p->simple_shell("),
    ("simple shell rollback asks the shell port",
     "simple shell rollback reports pending cleanup", "setupapply.c",
     "        if (!shell_item_step(s) || s->retirement || p->simple_shell ||",
     "        if (!shell_item_step(s) || s->retirement ||"),
    ("simple shell rollback removes the whole list",
     "simple shell failed upgrade reverses only its additions", "setupapply.c",
     "p->simple_shell(p->context, &a, SHELL_LIST_REVERSE,",
     "p->simple_shell(p->context, &a, SHELL_LIST_REMOVE,"),
    ("simple shell kept item holds removal", "simple shell kept item does not hold removal",
     "setupapply.c", "status == PORT_CONFLICT ? SHELL_CONFLICT : SHELL_FAILED;",
     "status == PORT_CONFLICT ? SHELL_PENDING : SHELL_FAILED;"),
    ("unreversed shell list reported failed",
     "simple shell cancelled install keeps the list pending until reversed", "setupapply.c",
     "so its items remain. */\n            t->status = PORT_PENDING;",
     "so its items remain. */\n            t->status = PORT_FAILURE;"),
    ("simple shell success enters generation", "simple shell success has no generation", "setupapply.c",
     "status == PORT_OK ? SHELL_SIMPLE :",
     "status == PORT_OK ? VERIFIED :"),
    ("early list work taken as done on a forward-only resume",
     "simple shell forward-only resume repeats the list", "setupapply.c",
     "        j.observed[s->after] = !p->simple_shell ? apply_shell_item(p, w, s, 1) :\n",
     "        j.observed[s->after] = !p->simple_shell ? apply_shell_item(p, w, s, 1) : 1 ? SHELL_SIMPLE :\n"),
    ("simple shell pending cleanup removes Setup", "simple shell pending cleanup retains Setup", "setupapply.c",
     "           (s->object.kind == OBJ_FILE && same_text(s->object.name, INSTALLED_SETUP)) ||",
     "           0 ||"),

)


def run_shell_items(build):
    build = build / "shell-items"
    build.mkdir()
    planner = HERE.parent / "setupplan.c"
    apply = HERE.parent / "setupapply.c"
    reading = run(build, planner, apply, fixture_arg="shell-items")
    print(reading.stdout, end="")
    if reading.returncode:
        raise SystemExit(reading.stderr or reading.returncode)
    if compiler()[1] == "/Fe":
        run_shell_fixtures(build)
        run_real_facts(build, takeover="shell-items")

    def reject(folder, mutation):
        name, fixture, source, before, after = mutation
        original = (HERE.parent / source).read_text(encoding="ascii")
        if original.count(before) != 1:
            raise SystemExit(f"{name}: expected one mutation site")
        changed = folder / source
        changed.write_text(original.replace(before, after), encoding="ascii")
        reading = run(folder, changed if source == planner.name else planner,
                      changed if source == apply.name else apply, fixture_arg="shell-items", mutant=name)
        if reading.returncode != 1 or f"FAIL fixture {fixture} line " not in reading.stdout:
            raise SystemExit(f"{name}: missing failure for {fixture}\n"
                             + reading.stdout + reading.stderr)
        print(f"Rejected {name}")

    side_by_side(build, SHELL_MUTATIONS, reject)


# Record 0011 section 7.6.9 planted faults: (name, fixture, source, before, after).
TOUCH_MUTATIONS = (
    ("touch pads bound without one", "touch pad not found", "setupplan.c",
     "    if (binding.presence != STATE_PRESENT) {\n        p->target = ids;", "    if (0) {\n        p->target = ids;"),
    ("touch pad IDs changed with the image", "touch pad upgrade and a second pad", "setupplan.c",
     "        binding = *current(p, &ids);\n", "        ;\n"),
    ("found touch screens left out", "touch screen found", "setupplan.c",
     "        if (listed((const char *)s->bytes, id))\n            continue;\n", "        continue;\n"),
    ("a pad's class key left out", "touch pad binding", "setupplan.c",
     "    for (;; --i) {\n        if (at >= s->length", "    for (i += i != 0;; --i) {\n        if (at >= s->length"),
    ("library's name kept until after the restart", "game pad removal", "setupplan.c",
     "    if (e && (e->flags & ENTRY_OWNED) && !(e->flags & ENTRY_SHARED) && same(&e->live, &e->installed))\n        change(p, named",
     "    if (0)\n        change(p, named"),
    ("library in use when rdc-winwdm was removed first", "driver host removed before Setup's drivers", "setupplan.c",
     "    if (hosted_gone(p, h))\n        return p->out->count != before;",
     "    if (hosted_gone(p, h)) {\n        p->out->count = before;\n        return 0;\n    }"),
    ("serial commit ordering", "serial install order", "setupplan.c",
     "        desired = serial_service(4, 0);", "        desired = serial_service(1, 0);"),
    ("hosted class left out", "hosted prerequisites and binding", "setupplan.c",
     '    for (i = 0; setup_hosted_class(&binding, h, i, key); ++i)\n'
     '        hosted_value(p, h, key, "Class", &value, 1);\n', "    key[i = 0] = 0;\n"),
    ("hosted class removed after Start", "hosted removal", "setupplan.c",
     '        for (i = 0; setup_hosted_class(setup_hosted_ids(p->sys, h), h, i, key); ++i)\n'
     '            change(p, object(OBJ_VALUE, key, "Class"), &absent, d->bit,\n'
     "                   STEP_WRITE, 0, 1);\n", "        key[i = 0] = 0;\n"),
    ("hosted class not checked at the start", "hosted prerequisites and binding", "setupplan.c",
     '"Class", &value, 1);', '"Class", &value, 0);'),
    ("changed hosted class deleted", "hosted class changed by another program", "setupplan.c",
     "i < LENGTH(names) || setup_hosted_class(setup_hosted_ids(p->sys, h), h, i - LENGTH(names), key)", "i < LENGTH(names)"),
    ("hosted commit ordering", "hosted prerequisites and binding", "setupplan.c",
     '        value = dword(4);\n        hosted_value(p, h, h->key, "Start", &value, 0);',
     '        value = dword(3);\n        hosted_value(p, h, h->key, "Start", &value, 0);'),
    ("hosted touch alone never completes", "hosted install cuts", "setupapply.c",
     "    return (b->component & ~(SETUP_HOSTED_COMPONENTS | CMP_COMMON)) &&\n", "    return\n"),
    ("generation retention", "serial generation retention", "setupplan.c",
     "        if (!removal && touch_referenced(p, refs[g])) {", "        if (0) {"),
    ("referenced staging slot replaced", "serial generation retention", "setupplan.c",
     "        (e->flags & ENTRY_OWNED) && touch_referenced(p, refs[g])) {",
     "        (e->flags & ENTRY_OWNED) && 0) {"),
    ("debug port check", "serial port checks", "setupplan.c",
     "    if (!link || (link->flags & SERIAL_DEBUGGER) ||", "    if (!link ||"),
    ("Sermouse pointer check", "serial port checks", "setupplan.c",
     "(link->flags & SERIAL_POINTER))))", "0)))"),
    ("foreign-entry hold", "touch foreign registrations", "setupplan.c",
     "    if (live == -2 || (live >= 0 && !editable(p, observed(p, &svc)))) {",
     "    if (live == -2) {"),
    ("unlisted serial key adopted", "serial key without a service", "setupplan.c",
     "    if (live == -1 && p->sys->serial_key) {", "    if (0) {"),
    ("foreign serial content removed", "serial foreign content", "setupplan.c",
     "        (p->sys->serial_key & (SERIAL_KEY_FOREIGN | SERIAL_KEY_UNREAD)))\n        block(",
     "        0)\n        block("),
    ("foreign serial content answered with a restart", "serial foreign content", "setupapply.c",
     "                if (serial_key_held(p, s, 0)) {", "                if (0) {"),
    ("serial key unnamed in a rollback", "serial foreign content rollback", "setupapply.c",
     "            return serial_key_held(p, s, 1) ?", "            return 0 ?"),
    ("unread serial key reported as foreign content", "unread serial key named as unread", "setupapply.c",
     "        !(fresh.serial_key & SERIAL_KEY_FOREIGN)) {", "        0) {"),
    ("serial key without a reading named as foreign", "serial key without a reading in a rollback",
     "setupapply.c", "        !(fresh.serial_key & SERIAL_KEY_FOREIGN)) {",
     "        (fresh.serial_key & SERIAL_KEY_UNREAD)) {"),
    ("hosted class unread at an upgrade's check boot", "hosted class lost in an upgrade", "setupapply.c",
     "        { OBJ_VALUE, SETUP_TOUCH_CLASS_KEY, \"Class\" }, { OBJ_VALUE,",
     "        { OBJ_VALUE, SETUP_TOUCH_KEY, \"Class\" }, { OBJ_VALUE,"),
    ("hosted image unread at an upgrade's check boot", "hosted image lost in an upgrade", "setupapply.c",
     "(i > 1 && i != image))", "i > 1)"),
    ("short PenMount name written", "serial choice longer than its field", "setupplan.c",
     "        if (choice[i] == 'p' && choice[i + 1] == 'm') {", "        if (0) {"),
    ("held inverse service deletion stops", "serial foreign content rollback", "setupapply.c",
     "             (s->object.kind == OBJ_SERVICE && s->component == CMP_SERIAL)))", "             0))"),
    ("foreign hosted entry hold", "touch foreign registrations", "setupplan.c",
     "        hosted_registered(p, h) || live != -1 || current(p, &start)->presence != STATE_ABSENT) {",
     "        live != -1) {"),
    ("test-only ID filter", "hosted prerequisites and binding", "setupplan.c",
     '    "USB\\\\VID_0430&PID_056A\\0";',
     '    "USB\\\\VID_0430&PID_056A\\0"\n    "USB\\\\VID_1209&PID_0005\\0";'),
    ("unhosted ID bound", "hosted prerequisites and binding", "setupplan.c",
     '    "USB\\\\VID_0430&PID_056A\\0";',
     '    "USB\\\\VID_04F3&PID_2D4A\\0"\n    "USB\\\\VID_0430&PID_056A\\0";'),
    ("all-set reference rule", "touch all-set reference rule", "setupplan.c",
     "    for (set = 0; set < count; ++set)", "    for (set = 0; set < count && !set; ++set)"),
    ("other-entry claim check", "touch foreign registrations", "setupplan.c",
     "    if (p->sys->hosted_claim[row].name[0]) {", "    if (0) {"),
    ("shipped ID claim", "touch shipped ID claim", "setupplan.c",
     "        if (same_name(id, shipped))\n            return 1;",
     "        if (0)\n            return 1;"),
    ("hosted activation hold", "hosted prerequisites and binding", "setupplan.c",
     "    if (!(p->sys->touch_qualified & h->activation) &&", "    if (0 &&"),
    ("held hosted touch loses its item", "held hosted touch keeps its item", "setupplan.c",
     "                   installs | (p->out->request.previous & (p->out->request.selected | p->kept)));",
     "                   installs);"),
    ("hosted registration lost with a control set", "hosted last known good", "setupapply.c",
     "                      setup_hosted_of(s->component) ? setup_hosted_of(s->component)->key : NULL;",
     "                      NULL;"),
    ("late host accepted", "hosted touch with a late host", "setupplan.c",
     "    if (!s->hosted_early && !s->host_fix)\n        return REASON_HOST_ORDER;\n", ""),
    ("late host refused at apply", "other drivers beside a late host", "setupapply.c",
     " &&\n             a->blocked_targets[i].reason != REASON_HOST_ORDER))", "))"),
    ("found panel unreported", "hosted panel with a late host", "setupplan.c",
     "(!s->hosted_found || p->request.operation == SETUP_UNINSTALL)", "1"),
    ("late host reported without a panel", "hosted panel with a late host", "setupplan.c",
     "(!s->hosted_found || p->request.operation == SETUP_UNINSTALL)", "0"),
    ("early host reported", "hosted touch with an early host", "setupplan.c",
     "    if (!s->touch_route || setup_hosted_reason(s) == REASON_NONE)", "    if (!s->touch_route)"),
    ("device record prefix", "hosted device record", "setupplan.c",
     "    return hashes == 2 && h->lists(system, id);", "    return h->lists(system, id);"),
    ("DisableKeyboard rule", "serial DisableKeyboard per version", "setupplan.c",
     "            shipped = dword(serial_keyboard(p) ? 0 : 1);", "            shipped = dword(0);"),
    ("inverse may select a deleted image", "serial generation flip", "setupplan.c",
     "        if ((int)g == selected || (int)g == before || !e || !(e->flags & ENTRY_OWNED) ||",
     "        if ((int)g == selected || !e || !(e->flags & ENTRY_OWNED) ||"),
    ("serial check boot", "serial install order", "setupplan.c",
     "        if (start & CMP_SERIAL)\n            serial_check(", "        if (0)\n            serial_check("),
    ("held inverse deletion stops", "serial upgrade rollback held deletion", "setupapply.c",
     "            (s->object.kind == OBJ_FILE ||\n             (s->object.kind == OBJ_SERVICE && s->component",
     "            (0 ||\n             (s->object.kind == OBJ_SERVICE && s->component"),
    ("retained keyboard stream restored", "serial DisableKeyboard per version", "setupplan.c",
     "            if (!serial_keyboard(p))\n                use_saved = 0;", ""),
    ("another joystick driver replaced", "game pad foreign joystick driver", "setupplan.c",
     "        hosted_value(p, h, SETUP_DRIVERS32, h->program, &value,\n"
     "                     current(p, &named)->presence == STATE_PRESENT);",
     "        change(p, object(OBJ_VALUE, SETUP_DRIVERS32, h->program), &value, h->component, STEP_WRITE, 0, 0);"),
    ("game pad HID class left out", "game pad binding", "setupplan.c",
     "      pad_classes, LENGTH(pad_classes),", "      pad_classes, 1,"),
    ("joystick driver not installed", "game pad binding", "setupplan.c",
     "        payload(p, library, h->component);\n", ""),
    ("claim of one row holds another", "game pad claimed by another driver", "setupplan.c",
     "    unsigned row = (unsigned)(h - setup_hosted), i;", "    unsigned row = 0, i;"),
    ("a registration that went with rdc-winwdm blocks the removal", "driver host removed before Setup's drivers", "setupplan.c",
     "    if (hosted_gone(p, h))\n        return p->out->count != before;\n", ""),
    ("take a joystick library nobody recorded", "game pad foreign library", "setupplan.c",
     "if (there && there->live.presence == STATE_PRESENT && !(there->flags & ENTRY_OWNED)) {", "if (0) {"),
    ("host Setup can prepare refused", "driver host Setup can prepare", "setupplan.c",
     "    if (!s->hosted_early && !s->host_fix)\n        return REASON_HOST_ORDER;",
     "    if (!s->hosted_early)\n        return REASON_HOST_ORDER;"),
    ("missing HID stand-in overlooked", "driver host Setup can prepare", "setupplan.c",
     "!((s->host_fix & HOST_REGISTER) && s->host_class)", "!(s->host_fix & HOST_REGISTER)"),
    ("LKG rows", "serial last known good", "setupapply.c",
     "                      s->component == CMP_SERIAL ? SETUP_TSER_KEY :\n", ""),
)


def serial_parity(output):
    """The compiled RDCTSER service row and /serial= words against their sources."""
    row = re.search(r"^TSER ([0-9a-f]+)$", output, re.M)
    if not row:
        raise SystemExit("missing compiled RDCTSER service row")
    for suffix in ("INI", "REG"):
        manual = (HERE.parent.parent / "inf" / f"RDCTSER.{suffix}").read_text("ascii")
        if bytes.fromhex(row[1]).lower() != service_payload(manual, "RDCTSER", suffix).lower():
            raise SystemExit(f"compiled RDCTSER service row differs from RDCTSER.{suffix}")
    words = [re.findall(r'"(\w+)"', re.search(pattern, path.read_text("ascii"), re.S)[1])
             for path, pattern in (
                 (HERE.parent / "setupargs.c", r"const controllers\[\] = \{(.*?)\};"),
                 (ROOT / "src" / "core" / "touch" / "core" / "twser.c", r"const names\[\] = \{(.*?)\};"))]
    if words[0] != words[1]:
        raise SystemExit(f"/serial= controllers {words[0]} differ from the driver's {words[1]}")


# The check of its fixture that each touch fault must fail.
TOUCH_ASSERTIONS = {
    "serial commit ordering":
        r'create && create->expected.presence == STATE_ABSENT && create->intended.bytes[0] == 4 '
        r'&& !strcmp(selector_text(&create->intended), "System32\\drivers\\RDCTSER.SYS")',
    "hosted class left out":
        r'got(OBJ_VALUE, touch_class.name, "Class", 0)->intended.type == SETUP_SZ && '
        r'!strcmp((const char *)got(OBJ_VALUE, touch_class.name, "Class", 0)->intended.bytes, '
        r'"HIDClass") && step_index(OBJ_VALUE, touch_class.name, "Class") > off->id && '
        r'step_index(OBJ_VALUE, touch_class.name, "Class") < on->id',
    "hosted class removed after Start":
        r'class_step && gone && class_step->id < gone->id && gone->intended.presence == '
        r'STATE_ABSENT',
    "hosted class not checked at the start":
        r'got(OBJ_VALUE, touch_class.name, "Class", 0)->ownership',
    "changed hosted class deleted":
        r'blocked_reason(CMP_HOSTED, REASON_OWNER, 1) == 1 && !component_steps(CMP_HOSTED) && '
        r'!step_index(OBJ_VALUE, touch_class.name, "Class")',
    "hosted commit ordering":
        r'off && off->intended.bytes[0] == 4 && on && on->intended.bytes[0] == 3 && on->ownership',
    "hosted touch alone never completes":
        r'r.code == EXIT_DONE || r.code == EXIT_FAILED',
    "generation retention":
        r'!plan.count && plan.result == EXIT_DONE',
    "referenced staging slot replaced":
        r'!plan.selected && blocked_reason(CMP_SERIAL, REASON_LOADED, 0) == 1 && '
        r'!component_steps(CMP_SERIAL)',
    "debug port check":
        r'plan.selected == CMP_SMB && blocked_reason(CMP_SERIAL, REASON_SERIAL, 0) == 1 && '
        r'!component_steps(CMP_SERIAL)',
    "Sermouse pointer check":
        r'!plan.selected && blocked_reason(CMP_SERIAL, REASON_SERIAL, 0) == 1',
    "foreign-entry hold":
        r'!plan.selected && blocked_reason(CMP_SERIAL, REASON_OWNER, 0) == 1 && '
        r'blocked_reason(CMP_HOSTED, REASON_OWNER, 0) == 1 && !plan.count',
    "unlisted serial key adopted":
        r'plan.selected == CMP_SMB && blocked_reason(CMP_SERIAL, REASON_OWNER, 0) == 1 && '
        r'!strcmp(plan.blocked_targets[0].object.name, SETUP_TSER_KEY) && '
        r'!component_steps(CMP_SERIAL)',
    "foreign serial content removed":
        r'blocked_reason(CMP_SERIAL, REASON_OWNER, 1) == 1 && !component_steps(CMP_SERIAL) && '
        r'plan.result == EXIT_PENDING',
    "foreign serial content answered with a restart":
        r'!r.restart && r.reason == REASON_OWNER && r.retained && !strcmp(r.retained->name, '
        r'SETUP_TSER_KEY)',
    "serial key unnamed in a rollback":
        r'!r.restart && r.reason == REASON_OWNER && r.retained && !strcmp(r.retained->name, '
        r'SETUP_TSER_KEY)',
    "unread serial key reported as foreign content":
        r'r.code == EXIT_PENDING && !r.restart && r.reason == REASON_EVIDENCE && !r.retained',
    "serial key without a reading named as foreign":
        r'r.code == EXIT_PENDING && !r.restart && r.reason == REASON_EVIDENCE && !r.retained',
    "hosted class unread at an upgrade's check boot":
        r'r.code == EXIT_FAILED && r.undone',
    "hosted image unread at an upgrade's check boot":
        r'r.code == EXIT_FAILED && r.undone',
    "short PenMount name written":
        r'choice && !strcmp((const char *)choice->intended.bytes, "COM1 38400 penmount3000")',
    "held inverse service deletion stops":
        r'r.code == EXIT_PENDING && durable_image(&fake, &tser_service)->presence == '
        r'STATE_PRESENT && durable_image(&fake, &tser_service)->bytes[0] == 4 && touch_bootable()',
    "foreign hosted entry hold":
        r'!plan.selected && blocked_reason(CMP_HOSTED, REASON_OWNER, 0) == 1',
    "test-only ID filter":
        r'ids && ids->intended.type == SETUP_MULTI_SZ && !memcmp(ids->intended.bytes, '
        r'"USB\\VID_0430&PID_056A\0\0", 23) && ids->intended.length == 23',
    "unhosted ID bound":
        r'ids && ids->intended.type == SETUP_MULTI_SZ && !memcmp(ids->intended.bytes, '
        r'"USB\\VID_0430&PID_056A\0\0", 23) && ids->intended.length == 23',
    "all-set reference rule":
        r'setup_touch_references(sets, 4, &known) == (TOUCH_REF_TSER | TOUCH_REF_TOUCH_B) && known',
    "other-entry claim check":
        r'plan.selected == CMP_SMB && blocked_reason(CMP_HOSTED, REASON_OWNER, 0) == 1 && '
        r'!strcmp(plan.blocked_targets[0].object.name, "Services\\WDMHOST\\Drivers\\OTHER")',
    "shipped ID claim":
        r'setup_hosted[0].lists(&sys, "usb\\vid_0430&pid_056a")',
    "hosted activation hold":
        r'plan.selected == CMP_SERIAL && blocked_reason(CMP_HOSTED, REASON_HOSTED, 1) == 1 && '
        r'!component_steps(CMP_HOSTED) && plan.result == EXIT_PENDING',
    "held hosted touch loses its item":
        r'plan.blocked == CMP_HOSTED && plan.count && !got(OBJ_SHELL, touch_item.name, '
        r'touch_item.value, 0)->retirement',
    "hosted registration lost with a control set":
        r'touch_bootable() && setup_inspect(&apply, &work, &resume.displayed).code == EXIT_DONE '
        r'&& !resume.displayed.sequence',
    "late host accepted":
        r'plan.selected == CMP_SERIAL && blocked_reason(CMP_HOSTED, REASON_HOST_ORDER, 0) == 1 && '
        r'!component_steps(CMP_HOSTED)',
    "late host refused at apply":
        r'r.code == EXIT_PENDING && r.reason == REASON_PENDING && r.restart',
    "found panel unreported":
        r'plan.selected == CMP_SERIAL && !plan.blocked_count && !component_steps(CMP_HOSTED) && '
        r'setup_host_order_notice(&sys, &plan)',
    "late host reported without a panel":
        r'!setup_host_order_notice(&sys, &plan)',
    "early host reported":
        r'plan.selected == CMP_HOSTED && !setup_host_order_notice(&sys, &plan)',
    "device record prefix":
        r'!setup_hosted_device(&sys, &setup_hosted[0], "USB#VID_0430&PID_056A")',
    "DisableKeyboard rule":
        r'keyboard && keyboard->intended.bytes[0] == 1 && !step_index(OBJ_VALUE, '
        r'"Services\\Kbdclass\\Parameters", "ConnectMultiplePorts")',
    "inverse may select a deleted image":
        r'plan.selected == CMP_SERIAL && step_index(OBJ_FILE, SETUP_TSER_IMAGE_B, "") && '
        r'!step_index(OBJ_FILE, SETUP_TSER_IMAGE, "")',
    "serial check boot":
        r'boot && (boot->component & CMP_SERIAL) && boot->serial_verify == VERIFY_RDC_SERIAL && '
        r'boot->inverse_serial_verify == VERIFY_RELEASED_SERIAL && '
        r'!strcmp(boot->serial_input.name, "\\Device\\Serial0") && '
        r'!strcmp(boot->serial_input.value, "COM1") && boot->inverse_after <= enable->id',
    "held inverse deletion stops":
        r'r.code == EXIT_PENDING && durable_image(&fake, &tser_file_b)->presence == STATE_PRESENT '
        r'&& !strcmp(selector_text(durable_image(&fake, &tser_service)), '
        r'"System32\\drivers\\RDCTSER.SYS")',
    "retained keyboard stream restored":
        r'keyboard && keyboard->intended.bytes[0] == 1 && !step_index(OBJ_VALUE, '
        r'"Services\\Kbdclass\\Parameters", "ConnectMultiplePorts")',
    "LKG rows":
        r'touch_bootable() && setup_inspect(&apply, &work, &resume.displayed).code == EXIT_DONE '
        r'&& !resume.displayed.sequence',
    "touch pads bound without one":
        r'plan.selected == CMP_PAD && blocked_reason(CMP_TOUCHPAD, REASON_NO_TOUCHPAD, 0) == 1 '
        r'&& !component_steps(CMP_TOUCHPAD)',
    "touch pad IDs changed with the image":
        r'step_index(OBJ_FILE, SETUP_TPAD_IMAGE_B, "") && !step_index(OBJ_VALUE, '
        r'SETUP_TPAD_KEY, "HardwareIds") && !step_index(OBJ_VALUE, TPAD_CLASS_2, "Class")',
    "found touch screens left out":
        r'setup_hosted_device(&sys, &setup_hosted[0], "USB#VID_1234&PID_00FF#1") && '
        r'setup_hosted_device(&sys, &setup_hosted[0], "USB#VID_0430&PID_056A#1") && '
        r'!setup_hosted_device(&sys, &setup_hosted[0], "USB#VID_1234&PID_00FE#1")',
    "a pad's class key left out":
        r'step_index(OBJ_FILE, SETUP_TPAD_IMAGE, "") < off->id && ids->id < on->id && '
        r'step_index(OBJ_VALUE, TPAD_CLASS, "Class") && step_index(OBJ_VALUE, TPAD_CLASS, '
        r'"Class") < on->id && step_index(OBJ_VALUE, TPAD_CLASS_2, "Class") && '
        r'step_index(OBJ_VALUE, TPAD_CLASS_2, "Class") < on->id',
    "library's name kept until after the restart":
        r'library_free()',
    "library in use when rdc-winwdm was removed first":
        r'!plan.blocked_count && library_free()',
    "another joystick driver replaced":
        r'plan.selected == CMP_HOSTED && blocked_reason(CMP_PAD, REASON_OWNER, 0) == 1 && '
        r'!component_steps(CMP_PAD) && !strcmp(plan.blocked_targets[0].object.value, '
        r'"joystick")',
    "game pad HID class left out":
        r'step_index(OBJ_VALUE, SETUP_PAD_KEY "\\AddReg\\USB#VID_054C&PID_0268", "Class") && '
        r'step_index(OBJ_VALUE, SETUP_PAD_KEY "\\AddReg\\USB#VID_057E&PID_2009", "Class")',
    "joystick driver not installed":
        r'step_index(OBJ_FILE, SETUP_PAD_IMAGE, "") < off->id && ids->id < on->id && '
        r'step_index(OBJ_FILE, SETUP_PAD_LIBRARY, "") && step_index(OBJ_FILE, '
        r'SETUP_PAD_LIBRARY, "") < joystick->id && joystick->id < on->id',
    "claim of one row holds another":
        r'plan.selected == CMP_HOSTED && blocked_reason(CMP_PAD, REASON_OWNER, 0) == 1',
    "a registration that went with rdc-winwdm blocks the removal":
        r'!plan.blocked_count && library_free()',
    "take a joystick library nobody recorded":
        r'plan.selected == CMP_HOSTED && blocked_reason(CMP_PAD, REASON_OWNER, 0) == 1 && '
        r'!component_steps(CMP_PAD)',
    "host Setup can prepare refused":
        r'plan.selected == (CMP_PAD | CMP_HOSTED) && setup_host_order_notice(&sys, &plan) == '
        r'HOST_NOTICE_NONE',
    "missing HID stand-in overlooked":
        r'!plan.selected && blocked_reason(CMP_PAD, REASON_HOSTED, 0) == 1 && '
        r'setup_host_order_notice(&sys, &plan) == HOST_NOTICE_USB',
}


SERIAL_ROW_MUTATIONS = (
    ("serial service Type", "s.length = 3;\n    s.bytes[0] = (unsigned char)start;\n    s.bytes[1] = 1;",
     "s.length = 3;\n    s.bytes[0] = (unsigned char)start;\n    s.bytes[1] = 2;"),
    ("serial service ErrorControl", "    s.bytes[2] = 1;\n    append(&s, SERIAL_DRIVER->display);",
     "    s.bytes[2] = 0;\n    append(&s, SERIAL_DRIVER->display);"),
    ("serial service Group",
     '    append(&s, SERIAL_DRIVER->display);\n    append(&s, "Pointer Port");',
     '    append(&s, SERIAL_DRIVER->display);\n    append(&s, "Extended Base");'),
)


def touch_parity(source):
    """Setup's early-NT touch tables against the INF, INI and ID inventory."""
    include = ROOT / "src" / "include"
    ids = runpy.run_path(str(include / "touch_ids.py"))
    hosted = ids["subset"](ids["read"](include / "touch-ids.txt"), "hosted")
    table = re.search(r"static const char touch_hardware_ids\[\] =\n(.*?);", source, re.S)[1]
    listed = [row.replace("\\\\", "\\") for row in re.findall(r'"([^"]*?)\\0"', table)]
    if not hosted or len(listed) != len(hosted) or {row.upper() for row in listed} != hosted:
        raise SystemExit(f"hosted HardwareIds {listed} differ from the hosted IDs {sorted(hosted)}")
    classes = re.findall(r'^#define SETUP_TOUCH_CLASS_KEY SETUP_TOUCH_KEY "\\\\AddReg\\\\([^"]*)"',
                         (HERE.parent / "setupcore.h").read_text("ascii"), re.M)
    if classes != [row.replace("\\", "#") for row in listed]:
        raise SystemExit(f"hosted class keys {classes} differ from the hosted IDs {listed}")
    inf = (ROOT / "src" / "wdm" / "rdctouch.inf").read_text(encoding="ascii")
    expected = []
    for section in ("RDC_Params", "RDC_TranslateDefault"):
        body = re.search(rf"^\[{section}\]\n(.*?)(?=\n\n|\n\[|\Z)", inf, re.S | re.M)[1]
        expected += [(name, int(value, 0)) for name, value in
                     re.findall(r"^HKR, Parameters, (\w+), 0x0001000[13], (\d+)$", body, re.M)]
    rows = re.search(r"static const struct setting rdctouch\[\] = \{(.*?)\n\};", source, re.S)[1]
    found = [(name, int(value, 16)) for name, value in
             re.findall(r'\{\s*"(\w+)",\s*(0x[0-9a-f]+)UL\s*\}', rows)]
    if found != expected:
        raise SystemExit("hosted Parameters differ from rdctouch.inf RDC_Params")
    print(f"{len(hosted)} hosted IDs and {len(found)} hosted Parameters match")


def run_legacy_touch(build):
    build = build / "legacy-touch"
    build.mkdir()
    planner = HERE.parent / "setupplan.c"
    apply = HERE.parent / "setupapply.c"
    touch_parity(planner.read_text(encoding="ascii"))
    reading = run(build, planner, apply, fixture_arg="legacy-touch")
    print(reading.stdout, end="")
    if reading.returncode:
        raise SystemExit(reading.stderr or reading.returncode)
    serial_parity(reading.stdout)

    def reject_row(folder, mutation):
        name, before, after = mutation
        original = planner.read_text(encoding="ascii")
        if original.count(before) != 1:
            raise SystemExit(f"{name}: expected one mutation site")
        changed = folder / planner.name
        changed.write_text(original.replace(before, after), encoding="ascii")
        reading = run(folder, changed, apply, fixture_arg="legacy-touch", mutant=name)
        if not re.search(r"^TSER [0-9a-f]+$", reading.stdout, re.M):
            raise SystemExit(f"{name}: no compiled service row\n{reading.stdout[-2000:]}{reading.stderr}")
        try:
            serial_parity(reading.stdout)
        except SystemExit as failure:
            if "service row differs" not in str(failure):
                raise
            print(f"Rejected {name}")
        else:
            raise SystemExit(f"{name}: the service row check accepted the change")

    def reject(folder, mutation):
        name, fixture, source, before, after = mutation
        original = (HERE.parent / source).read_text(encoding="ascii")
        if original.count(before) != 1:
            raise SystemExit(f"{name}: expected one mutation site")
        changed = folder / source
        changed.write_text(original.replace(before, after), encoding="ascii")
        if name in ("test-only ID filter", "unhosted ID bound"):
            try:
                touch_parity(changed.read_text(encoding="ascii"))
            except SystemExit:
                pass
            else:
                raise SystemExit(f"{name}: the ID inventory check accepted the change")
        reading = run(folder, changed if source == planner.name else planner,
                      changed if source == apply.name else apply, fixture_arg="legacy-touch", mutant=name)
        if reading.returncode != 1 or not any(
                line.startswith(f"FAIL fixture {fixture} line ") and
                line.endswith(": " + TOUCH_ASSERTIONS[name]) for line in reading.stdout.splitlines()):
            raise SystemExit(f"{name}: missing failure for {fixture}\n"
                             + reading.stdout[-4000:] + reading.stderr)
        print(f"Rejected {name}")

    side_by_side(build, SERIAL_ROW_MUTATIONS, reject_row)
    side_by_side(build, TOUCH_MUTATIONS, reject)
    print(f"{len(TOUCH_MUTATIONS)} early-NT touch mutations rejected")


PARTS = ("catalog", "facts", "ports", "entry", "records", "s5", "plan")
# The steps of the entry part, the longest: --part entry-NAME runs one of them.
ENTRY_STEPS = ("run", "mutants", "shell", "touch", "registry", "host")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--shell-items", action="store_true")
    parser.add_argument("--shell-writer", action="store_true")
    parser.add_argument("--facts-only", action="store_true")
    parser.add_argument("--file-port", action="store_true")
    parser.add_argument("--registry-port", action="store_true")
    parser.add_argument("--agent-cleanup", action="store_true",
                        help="run the focused monitor and leftover Setup fixtures")
    parser.add_argument("--file-route", action="store_true",
                        help="run the focused file port fixtures and mutations")
    parser.add_argument("--boot-token", action="store_true",
                        help="run the focused boot witness and deleted-token fixtures")
    parser.add_argument("--legacy-exact", action="store_true")
    parser.add_argument("--recorded", metavar="NAME", nargs="?", const="",
                        help="whole PCs through the fact adapter; NAME selects the planted faults")
    parser.add_argument("--last-known-good", action="store_true")
    parser.add_argument("--legacy-touch", action="store_true",
                        help="early-NT serial and hosted touch fixtures and planted faults")
    parser.add_argument("--part", choices=PARTS + tuple("entry-" + name for name in ENTRY_STEPS),
                        help="run one part of the full run")
    parser.add_argument("--plan-only", action="store_true")
    parser.add_argument("--entry-only", action="store_true")
    parser.add_argument("--catalog-only", choices=("s5_catalog_release",))
    parser.add_argument("--build-dir", type=Path, help="parent directory for temporary builds")
    parser.add_argument("--baseline", type=Path, help=argparse.SUPPRESS)
    parser.add_argument("--apply-baseline", type=Path, help=argparse.SUPPRESS)
    args = parser.parse_args()
    directory = None
    if args.build_dir is not None:
        directory = Path(os.path.abspath(args.build_dir))
        if HERE != Path(os.path.abspath(__file__)).parent or directory.resolve() != directory or not directory.is_dir():
            raise SystemExit("The requested build directory must exist without redirection.")
    baseline_dir = directory if directory is not None else Path(gettempdir()).resolve()
    with TemporaryDirectory(prefix="nt-setup-", dir=directory) as work:
        build = Path(work)
        planner = HERE.parent / "setupplan.c"
        if args.shell_writer:
            run_args(build)
            run_shell_writer(build)
            return 0
        if args.shell_items:
            run_shell_items(build)
            return 0
        if args.agent_cleanup:
            run_agent_cleanup(build)
            return 0
        if args.apply_baseline:
            base = args.apply_baseline.resolve()
            if base.parent != baseline_dir:
                raise SystemExit("The baseline must be in the build parent directory.")
            reading = run(build, planner, base)
            print(reading.stdout, end="")
            return reading.returncode
        if args.baseline:
            base = args.baseline.resolve()
            if base.parent != baseline_dir:
                raise SystemExit("The baseline must be in the build parent directory.")
            reading = run(build, base)
            print(reading.stdout, end="")
            return reading.returncode
        if args.recorded is not None:
            run_recorded(build, args.recorded)
            return 0
        if args.legacy_touch:
            run_legacy_touch(build)
            return 0
        if args.last_known_good:
            if compiler()[1] != "/Fe":
                raise SystemExit("--last-known-good requires the Windows fixture compiler.")
            run_last_known_good(build)
            return 0
        if args.legacy_exact:
            if compiler()[1] != "/Fe":
                raise SystemExit("--legacy-exact requires MSVC 6.0 for the registry and restart port fixtures.")
            run_legacy_exact(build)
            return 0
        if args.file_port:
            if compiler()[1] != "/Fe":
                raise SystemExit("--file-port requires MSVC 6.0.")
            run_file_fixture(build)
            for mutation in I2C_FACT_MUTATIONS + FILE_PORT_MUTATIONS:
                if mutation[-1] == "portfile.c":
                    run_file_fixture(build, mutation)
            run_file_swap_fixture(build)
            for mutation in FILE_SWAP_MUTATIONS:
                run_file_swap_fixture(build, mutation)
            return 0
        if args.registry_port:
            run_registry_ports(build)
            run_host_port(build)
            return 0
        if args.facts_only:
            return run_real_facts(build, focused=True)
        if args.entry_only:
            run_entry(build)
            return 0
        if args.file_route:
            if compiler()[1] != "/Fe":
                raise SystemExit("--file-route requires MSVC 6.0.")
            run_file_routes(build)
            run_real_file_routes(build)
            reading = run(build, planner, HERE.parent / "setupapply.c", fixture_arg="file-route")
            print(reading.stdout, end="")
            return reading.returncode
        if args.boot_token:
            return run_boot_token(build, planner)
        if not args.plan_only:
            fixture = HERE / "tcatalog.py"
            catalog_tests = runpy.run_path(str(fixture))
            if args.catalog_only:
                catalog_tests["run_catalog_fixtures"](build, fixture=args.catalog_only)
                return 0
            # The full run is these parts in this order. --part runs one of them,
            # so that they can run side by side; "plan" is what follows the block.
            def part(name):
                return args.part in (None, name)

            real_facts_available = compiler()[1] == "/Fe"
            if part("catalog"):
                catalog_tests["run_catalog_fixtures"](build)
                runpy.run_path(str(HERE / "tcatalog_mutations.py"))["run_catalog_mutations"](
                    build, catalog_tests["SCRIPTS"], fixture)
                check_inf_runtime_inventory(build)
                run_args(build)
            if part("facts"):
                if real_facts_available:
                    run_real_facts(build, focused=True)
                run_real_facts(build)
                side_by_side(build, REAL_FACT_MUTATIONS, lambda folder, mutation: run_real_facts(
                    folder, mutation=mutation))
                run_real_facts(build, mutation=I2C_FILE_OWNERSHIP_MUTATION, takeover=True)
                if real_facts_available:
                    side_by_side(build, I2C_FACT_MUTATIONS, lambda folder, mutation: run_real_facts(
                        folder, focused=True, mutation=mutation))
                    print(f"{len(I2C_FACT_MUTATIONS)} I2C fact mutations rejected", flush=True)
            if part("ports"):
                run_setup_log(build)
                run_calkeep(build)
                run_restart_fixtures(build)
                run_agent_cleanup(build, restart_already_run=True)
                if real_facts_available:
                    reject_boot_mutations(build)
                    run_probe_fixture(build)
                run_file_routes(build)
                run_real_file_routes(build)
                side_by_side(build, FILE_PORT_MUTATIONS, run_file_fixture)
                run_file_swap_fixture(build)
                side_by_side(build, FILE_SWAP_MUTATIONS, run_file_swap_fixture)
                run_calibration_fixture(build)
            entry = dict(zip(ENTRY_STEPS, (
                lambda: run_entry(build),
                lambda: runpy.run_path(str(HERE / "tentry_mutations.py"))["run_entry_mutations"](
                    build, HERE.parent, compiler, invoke),
                lambda: run_shell_items(build),
                lambda: run_legacy_touch(build),
                lambda: run_registry_ports(build),
                lambda: run_host_port(build))))
            for name, step in entry.items():
                if part("entry") or args.part == "entry-" + name:
                    step()
            if args.part in ("entry-registry", "entry-host") and os.name != "nt":
                raise SystemExit(f"--part {args.part} needs Windows")
            if args.part in ("records", "s5", "entry-run", "entry-mutants", "entry-shell") and not real_facts_available:
                raise SystemExit(f"--part {args.part} needs the MSVC 6 compiler")
            if part("records") and real_facts_available:
                run_legacy_exact(build)
                run_recorded(build)
                run_last_known_good(build)
            if part("s5") and real_facts_available:
                # The engine for Windows 2000 to 7, with its own planted faults.
                windows_2000_to_7 = build / "s5"
                windows_2000_to_7.mkdir()
                runpy.run_path(str(HERE / "run_s5.py"))["run_s5"](windows_2000_to_7)
            if not part("plan"):
                return 0
        reading = run(build, planner, use_fake=not args.plan_only)
        print(*(line for line in reading.stdout.splitlines() if not line.startswith(("PARITY ", "PARAM "))),
              sep="\n")
        if reading.returncode:
            return reading.returncode
        compiled_parity(reading.stdout)
        apply = HERE.parent / "setupapply.c"
        if not args.plan_only:
            reading = run(build, planner, apply)
            print(reading.stdout, end="")
            if reading.returncode:
                return reading.returncode
        original = planner.read_text(encoding="ascii")
        default_parity(original)

        def reject(build, mutation):
            name, before, after = mutation
            if original.count(before) != 1:
                raise SystemExit(f"{name}: expected one mutation site")
            changed = build / "mutant.c"
            changed.write_text(original.replace(before, after), encoding="ascii")
            result = run(build, changed, mutant=name)
            match = re.search(r"^(\d+) checks, ([1-9]\d*) failures$", result.stdout, re.M)
            expected = PLAN_ASSERTIONS[name]
            failed = [line for line in result.stdout.splitlines() if line.startswith("FAIL line ")]
            if result.returncode != 1 or not match or not any(expected in line for line in failed):
                raise SystemExit(f"{name}: missing failure for {expected}\n" +
                                 "\n".join(failed) + result.stderr)
            print(f"Rejected {name} ({match[2]} failing checks)")

        def reject_parity(build, mutation):
            name, before, after = mutation
            if original.count(before) != 1:
                raise SystemExit(f"{name}: expected one parity mutation site")
            changed = build / "mutant.c"
            changed.write_text(original.replace(before, after), encoding="ascii")
            reading = run(build, changed, mutant=name)
            try:
                compiled_parity(reading.stdout)
            except SystemExit as failure:
                if not any(message in str(failure) for message in
                           ("compiled service or class payload differs", "compiled Parameters payload differs")):
                    raise
                print(f"Rejected {name} ({failure})")
            else:
                raise SystemExit(f"{name}: compiled parity rejection missing")

        side_by_side(build, MUTATIONS, reject)
        side_by_side(build, PARITY_MUTATIONS, reject_parity)
        print(f"{len(MUTATIONS) + len(PARITY_MUTATIONS)} PLAN mutations rejected")
        if args.plan_only:
            return 0
        reject_provider_mutations(build, planner, apply)
        reject_fake_registry_mutations(build, planner, apply)
        apply_source = apply.read_text(encoding="ascii")
        side_by_side(build, APPLY_MUTATIONS, lambda folder, mutation: print(
            reject_apply_mutation(folder, planner, apply_source, mutation)))
        print(f"{len(APPLY_MUTATIONS)} APPLY mutations rejected")
    return 0


REGISTRY_MUTATIONS = (
    ("a subkey unreadable without a backup provider again", "real_registry_read(&system, &key, &seen)",
     "    if (object->kind == OBJ_SUBTREE && !backups) {", "    if (object->kind == OBJ_SUBTREE && !backups && !path[0]) {"),
    ("a subkey removed without a backup", "list_opens == opens",
     "        if (!backups)\n            return PORT_FAILURE;\n#endif\n        status", "#endif\n        status"),
    ("refuse the entry of a hosted driver", "foreign_host(paths[i].path) == paths[i].foreign",
     "if (!lstrcmpiA(leaf, setup_hosted[row].name))", "if (!row && !lstrcmpiA(leaf, setup_hosted[row].name))"),
    ("write another driver's entry", "foreign_host(paths[i].path) == paths[i].foreign",
     "            return 0;\n    return 1;\n}\n\n/* The host's own", "            return 0;\n    return 0;\n}\n\n/* The host's own"),
    ("the host's list of drivers cannot be made", "set.count == 2", "(foreign_host(path) && !host_list(path)) || (service_root", "foreign_host(path) || (service_root"),
    ("take a list of another type as Setup's own", "memcmp(live.bytes, wanted.bytes, 32)",
     "if (type != REG_MULTI_SZ)\n            hash_add", "if (0)\n            hash_add"),
    ("write a list for a digest Setup does not hold", "PORT_FAILURE && !sets",
     "if (s->bytes[i] != h->digest[i])", "if (0)"),
    ("host notes keep the entry", "cases[i].gone ? PORT_OK", "(!values || (host && host_notes(key, values)))", "!values"),
    ("another program's value goes with the entry", "cases[i].gone ? PORT_OK",
     "if (!seen || (seen & 1) + (seen >> 1) != values)\n        return 0;", "if (!seen)\n        return 1;"),
    ("leave out a key information result", "data && security && timestamp",
     "&data_length, &security, &written);", "&data_length, (LPDWORD)(security = 0), &written);"),
    ("delete a pre-existing registry key", "keys[1].exists",
     "if (image.type == SETUP_KEY_CREATION && image.type == tag->type &&",
     "if (image.type != SETUP_KEY_CREATION && !children && !values)\n"
     "            status = remove(key) >= 0 ? PORT_OK : PORT_FAILURE;\n"
     "        else if (image.type == SETUP_KEY_CREATION && image.type == tag->type &&"),
    ("delete a replacement registry key", "&obsolete) == PORT_CONFLICT && keys[2].exists",
     "for (i = 0; i < tag->length && image.bytes[i] == tag->bytes[i]; ++i)",
     "for (i = 0; i < tag->length; ++i)"),
    ("delete a key with a foreign value", "keys[2].values == 1",
     "i == tag->length && (!values || (host && host_notes(key, values)))", "i == tag->length"),
    ("try to delete a key with a foreign subkey", "keys[2].children == 1",
     "image.length == tag->length && !children)", "image.length == tag->length)"),
)


HIDI_REGISTRY_MUTATIONS = (
    ("delete a service root with a last-moment foreign value", "keys[1].exists && remove_calls == before",
     "    if (service_root(path)) {\n        if (!hidi_key(ctx, object))",
     "    if (service_root(path) && !hidi_key(ctx, object)) {\n        if (!hidi_key(ctx, object))"),
    ("write to a replacement service root", "== PORT_CONFLICT && !replacement.values",
     "    if (tagged) {", "    if (tagged && snapshot->presence == STATE_ABSENT) {"),
    ("ignore same-root typed value drift", "== PORT_CONFLICT && keys[1].start == 23",
     "        if (status == PORT_OK) {\n            real_snapshot_clear(&live);",
     "        if (0 && status == PORT_OK) {\n            real_snapshot_clear(&live);"),
    ("ignore a typed value that vanishes", "!vanish_on_write_open && !keys[1].values",
     "(!expected || live.presence != expected->presence ||", "(!expected ||"),
    ("ignore a type-only typed value change", "!retype_on_write_open && keys[1].type == REG_BINARY",
     "(live.type != expected->type || live.length != expected->length))))",
     "(live.length != expected->length))))"),
    ("delete from a replacement service root", "== PORT_CONFLICT && replacement.values",
     "    if (tagged) {", "    if (tagged && snapshot->presence == STATE_PRESENT) {"),
)


# Each: name, the failing check's text, source text, faulty text.
HOST_MUTATIONS = (
    ("a keyboard beside the pad overlooked", "another device taken from the log",
     '!lstrcmpA(p + 9, ": reports of a touchpad")', 'after(p + 9, ": reports of a touchpad") != NULL'),
    ("the word of another device taken", "another device taken from the log",
     "            pad = i == 9 && ", "            pad = "),
    ("the start of another node taken", "another device taken from the log",
     "node && pad && i == digits &&", "node && pad &&"),
    ("take a device without the touch pad mark", "list.length == sizeof(want)",
     "size == sizeof(mark) && mark == wanted)", "size == sizeof(mark) && (wanted || !mark))"),
    ("keep an ID that another device of it takes back", "list.presence == STATE_ABSENT",
     "                drop_id(list, id);", "                ;"),
    ("take a touch pad's ID twice", "list.length == sizeof(want)",
     "            if (!lstrcmpiA((const char *)list->bytes + at, id))\n                return;",
     "            if (0)\n                return;"),
    ("write past the ID list", "list.length <= SETUP_DATA",
     "    if (at + n + 1 > SETUP_DATA)\n        return;", "    if (at + n + 1 > SETUP_DATA + 32)\n        return;"),
    ("register without the host's file", "!host_kit(&machine, 0, &kit) && kit", "if (!present && (!join(", "if (present && (!join("),
    ("use a kit without the early start", "!host_kit(&machine, 1, &kit) && kit", "if (!knows_early(tool))", "if (0)"),
    ("look beside HOST alone", "host_kit(&machine, 1, &kit) == HOST_EARLY", "place < 2 * count; ++place", "place < 2 * count; place += 2"),
    ("leave the key above the note", '!find("Software\\\\RDC", "")', "if ((old & HOST_PARENT_MADE) &&", "if (0 &&"),
    ("take a key above the note that was there", "real_host_note(HOST_EARLY) && real_host_note(0) && find",
     "if ((old & HOST_PARENT_MADE) &&", "if ("),
    ("take the host while a driver waits for a restart", "!ran[0] && find(NOTE", "if (users & 5)", "if (users & 4)"),
    ("take the host from another driver", "!ran[0] && !find(NOTE", "error = users ?", "error = 0 ?"),
    ("look at the running control set alone", "!ran[0] && !find(NOTE", "                     host_users(set) : 4U;", "                     0 : 4U;"),
    ("a retired driver of Setup's in another set holds the host", '" host unregister;"', "start < 4 ? 1U : 0", "1U"),
    ("give back what the user had off", '" early off;"', "note & HOST_WAS_OFF ?", "0 ?"),
    ("a second command beside one that still runs", "early restore", "surviving = WaitForSingleObject", "surviving = 0 && WaitForSingleObject"),
    ("the note goes while HOSTCTL still runs", "real_host_note(HOST_REGISTER) && !real_host_give_back", "    if (surviving)\n        return 0;\n", ""),
    ("the note goes though the hand-back failed", "!real_host_give_back(&machine) && find", "    if (done)\n        real_host_note(0);", "    real_host_note(0);"),
    ("a failed hand-back passes", "!real_host_give_back(&machine) && find", "done = code == 0 ||", "done = 1 ||"),
    ("take back what another Setup prepares", "!real_host_claim(&machine) && real_host_give_back", "    if (!real_host_claim(system)) {", "    if (0) {"),
    ("an unreadable control set number is none", "!ran[0] && find(NOTE", "error == ERROR_FILE_NOT_FOUND || (error == ERROR_SUCCESS && type == REG_DWORD && !set)",
     "error != ERROR_SUCCESS || !set"),
    ("the note goes before the command", "note_at_run & HOST_REGISTER", "        done = 0;\n        if (host_kit(",
     "        done = 0;\n        real_host_note(0);\n        if (host_kit("),
)


def run_host_port(build):
    if os.name != "nt":
        return
    cmd, output_flag, include_flag, env = compiler()
    env.update(TEMP=str(build), TMP=str(build), TMPDIR=str(build))
    exe = build / "thost.exe"
    sources = [str(HERE / "thost.c"), str(HERE.parent / "setupplan.c")]
    if output_flag == "/Fe":
        cmd.remove("/Za")  # The fixture includes the Windows headers.
        args, define = [*sources, output_flag + str(exe), "/link", "user32.lib"], "/D"
    else:
        args, define = [*sources, output_flag, str(exe), "-luser32"], "-D"

    def read(extra, mutant=None):
        built = invoke(cmd + extra + args, build, env)
        require_built(built, mutant)
        return invoke([str(exe)], build, env)

    reading = read([])
    print(reading.stdout, end="")
    if reading.returncode:
        raise SystemExit(reading.stderr or reading.returncode)
    source = (HERE.parent / "porthost.c").read_text(encoding="ascii")
    extra = [include_flag + str(build), include_flag + str(HERE.parent),
             define + 'TEST_HOST_SOURCE="host-mutant.c"']
    for name, assertion, before, after in HOST_MUTATIONS:
        if source.count(before) != 1:
            raise SystemExit(f"{name}: expected one mutation site in porthost.c")
        (build / "host-mutant.c").write_text(source.replace(before, after), encoding="ascii")
        reading = read(extra, name)
        failed = [line for line in reading.stdout.splitlines() if line.startswith("FAIL line ")]
        if reading.returncode != 1 or not any(assertion in line for line in failed):
            raise SystemExit(f"{name}: rejection missing\n{reading.stdout}{reading.stderr}")
        print(f"Rejected {name} ({len(failed)} failing driver host checks)")


def run_registry_ports(build, legacy_only=False):
    if os.name != "nt":
        return
    cmd, output_flag, include_flag, env = compiler()
    env.update(TEMP=str(build), TMP=str(build), TMPDIR=str(build))
    exe = build / "treg.exe"
    test = str(HERE / "treg.c")
    plan = str(HERE.parent / "setupplan.c")
    if output_flag == "/Fe":
        cmd.remove("/Za")  # The fixture includes the Windows headers.
        args = [test, plan, output_flag + str(exe), "/link", "advapi32.lib"]
        define = "/D"
    else:
        args = [test, plan, output_flag, str(exe), "-ladvapi32"]
        define = "-D"

    def read(extra, mutant=None):
        built = invoke(cmd + extra + args, build, env)
        require_built(built, mutant)
        return invoke([str(exe)] + (["legacy-hidi"] if legacy_only else []), build, env)

    reading = read([])
    print(reading.stdout, end="")
    if reading.returncode:
        raise SystemExit(reading.stderr or reading.returncode)

    source = (HERE.parent / "portreg.c").read_text(encoding="ascii")
    changed = build / "registry-mutant.c"
    extra = [include_flag + str(build), include_flag + str(HERE.parent),
             define + 'TEST_REGISTRY_SOURCE="registry-mutant.c"']
    mutations = HIDI_REGISTRY_MUTATIONS if legacy_only else REGISTRY_MUTATIONS + HIDI_REGISTRY_MUTATIONS
    for name, assertion, before, after in mutations:
        if source.count(before) != 1:
            raise SystemExit(f"{name}: expected one registry mutation site")
        changed.write_text(source.replace(before, after), encoding="ascii")
        reading = read(extra, name)
        failed = [line for line in reading.stdout.splitlines() if line.startswith("FAIL line ")]
        if reading.returncode != 1 or not any(assertion in line for line in failed):
            raise SystemExit(f"{name}: rejection missing\n{reading.stdout}{reading.stderr}")
        print(f"Rejected {name} ({len(failed)} failing registry checks)")
    if legacy_only:
        return
    source = (HERE.parent / "portscm.c").read_text(encoding="ascii")
    changed = build / "scm-port-mutant.c"
    extra = [include_flag + str(build), include_flag + str(HERE.parent),
             define + 'TEST_SCM_PORT_SOURCE="scm-port-mutant.c"']
    for name, assertion, before, after in SCM_PORT_MUTATIONS:
        if source.count(before) != 1:
            raise SystemExit(f"{name}: expected one service port mutation site")
        changed.write_text(source.replace(before, after), encoding="ascii")
        reading = read(extra, name)
        failed = [line for line in reading.stdout.splitlines() if line.startswith("FAIL line ")]
        if reading.returncode != 1 or not any(assertion in line for line in failed):
            raise SystemExit(f"{name}: rejection missing\n{reading.stdout}{reading.stderr}")
        print(f"Rejected {name}")


SCM_PORT_MUTATIONS = (
    ("repeat the unchanged type", "change_form == expected",
     "old.type == data.type ?", "0 ?"),
    ("repeat the unchanged start", "change_form == expected",
     "old.start == data.start ?", "0 ?"),
    ("repeat the unchanged error control", "change_form == expected",
     "old.error == data.error ?", "0 ?"),
    ("repeat the unchanged path", "change_form == expected",
     "same_bytes(old.image, data.image, 0) ?", "0 ?"),
    ("repeat the unchanged group", "change_form == expected",
     "same_bytes(old.group, data.group, 0) ?", "0 ?"),
    ("repeat the unchanged display name", "change_form == expected",
     "same_bytes(old.display, data.display, 0) ?", "0 ?"),
    ("repeat the unchanged dependencies", "change_form == expected",
     "same_bytes(old.dependencies, data.dependencies, 1) ?", "0 ?"),
    ("hold a change whose present configuration cannot be read", "CHANGE_EVERY",
     "if (!ChangeServiceConfigA(service,\n                    known &&",
     "if (!known)\n                status = PORT_FAILURE;\n            else if (!ChangeServiceConfigA(service,\n                    known &&"),
    ("collate the texts", "change_form == expected",
     "same_bytes(old.display, data.display, 0) ?", "!lstrcmpA(old.display, data.display) ?"),
    ("compare only the first dependency", "change_form == expected",
     "same_bytes(old.dependencies, data.dependencies, 1) ?",
     "same_bytes(old.dependencies, data.dependencies, 0) ?"),
)


SHELL_WRITER_MUTATIONS = (
    ("the helper waits for Program Manager's dialog", "Sleep(SHELL_BUSY_STEP);", "return 0;"),
    ("a dialog left open is left for the next logon", "            return 0;\n        Sleep",
     "            break;\n        Sleep"),
    ("link not on the disk", "if (!flush_handle(stage)) {", "if (0) {"),
    ("blank link", "    } while (ok && got);", "    } while (0);\n    ok = ok && got;"),
    ("blank link", "            ok = !data[i];", "            ok = i > 3 || !data[i];"),
    ("foreign file at a staged name kept", "(hr != LINK_DIFFERS && link_header(stage))",
     "hr != LINK_DIFFERS"),
    ("continuation of an unattended NT 4.0 run", "    p->trigger_unattended = r->os == OS_NT40;", "    ;"),
    ("continuation of an unattended NT 4.0 run", "    p->trigger_unattended = r->os == OS_NT40;",
     "    p->trigger_unattended = 1;"),
    ("torn stage dropped", "(hr != LINK_DIFFERS && link_header(stage))", "0"),
    ("first NUL", "return n && bounded(out, n);",
     "return n && bounded(out, n) && (DWORD)lstrlenA(out) + 1 == n;"),
    ("missing NUL", "return n && bounded(out, n);", "return n != 0;"),
    ("peer proof", "partner == window && d->owner(partner, &peer) && peer == pid",
     "partner && d->owner(partner, &peer) && peer"),
    ("personal create", 'add(macro, sizeof(macro), ",0)]")',
     'add(macro, sizeof(macro), ",1)]")'),
    ("common scope rejected", '(*rest && lstrcmpA(rest, "0"))', "(*rest && !name[0])"),
    ("group collision", "listed_command(state.command, item);\n        return PORT_CONFLICT;",
     "listed_command(state.command, item);\n        return PORT_OK;"),
    ("scoped add", '"ShowGroup", item->group, "", ",1,0)]"))\n            return PORT_FAILURE;',
     '"ShowGroup", item->group, "", ",1,1)]"))\n            return PORT_FAILURE;'),
    ("nonempty group", "if (remove && state.count)\n            return PORT_PENDING;",
     "if (remove && state.count)\n            return PORT_OK;"),
    ("rejected delete still present", "status = read_back(d, item, &state, remove);\n"
     "    if (status != PORT_OK && status != PORT_PENDING)\n        return PORT_FAILURE;",
     "if (remove)\n        return PORT_OK;\n    status = read_back(d, item, &state, remove);\n"
     "    if (status != PORT_OK && status != PORT_PENDING)\n        return PORT_FAILURE;"),
    ("rejected delete confirmed absent", "        if (!remove)\n            return PORT_FAILURE;",
     "        return PORT_FAILURE;"),
    ("absent delete omitted", "if (remove && (!state.present || (!is_group && status == PORT_OK)))\n"
     "        return PORT_NO_CHANGE;", "if (remove && !state.present)\n        return PORT_NO_CHANGE;"),
    ("rejected add not success", "            return PORT_FAILURE;\n    }\n    status = read_back",
     "            return PORT_OK;\n    }\n    status = read_back"),
    ("timed-out add stays listed", "            *created = 1;\n",
     "            *created = 0;\n"),
    ("schedule even with monitor disabled", "rec->pending = 1;\n        rec->wanted |= 1UL << HELPER;",
     "rec->pending = 1;\n        if (monitor)\n            rec->wanted |= 1UL << HELPER;"),
    ("foreign helper account", "if (program_manager && !same_account(rec))",
     "if (program_manager && work != RUN_SHELL && !same_account(rec))"),
    ("cancel before foreign deletion", "if (work == REMOVE_SHELL && rec->pending)",
     "if (work == REMOVE_SHELL && rec->pending && same_account(rec))"),
    ("cancelled helper only removes itself", "if (work != RUN_SHELL || rec->pending)",
     "if (work != RUN_SHELL || rec->wanted)"),
    ("partial failure leaves successful creations", "if (created > 0 || (remove &&",
     "if (created > 0 || (!remove && status == PORT_FAILURE) || (remove &&"),
    ("record successful item", "rec->created ^= bit;", "rec->created &= ~bit;"),
    ("remove only recorded items", "if (remove ? !(rec->created & bit) :",
     "if (remove ? !(rec->wanted & bit) :"),
    ("link save and reload", "hr = link_access(create, wide, item, 0);",
     "hr = S_OK;"),
    ("link collision", "if (!remove)\n            return PORT_CONFLICT;",
     "if (!remove)\n            return PORT_OK;"),
    ("link delete", "if (hr != S_OK || !DeleteFileA(path))",
     "if (hr != S_OK || !DeleteFileA(item->target))"),
    ("replaced link kept", "            hr = link_session(item, path, 0);",
     "            hr = S_OK;"),
    ("link appearing before publication kept", "    if (!MoveFileA(stage, path)) {",
     "    if (!MoveFileA(stage, path) && (!DeleteFileA(path) || !MoveFileA(stage, path))) {"),
    ("leftover stage replaced", "        if (!DeleteFileA(stage))\n            return 0;\n    }\n"
     "    return !own_stage(item, path, stage);", "        return 0;\n    }\n    return 1;"),
    ("blank stage dropped", "(blank_link(stage) || link_session(item, stage, 0) == S_OK)",
     "(link_session(item, stage, 0) == S_OK)"),
    ("link at the staged name kept", "    for (n = 0; n < STAGES && stage_name(stage, path, n); ++n) {",
     "    for (n = 0; n < 1 && stage_name(stage, path, n); ++n) {"),
    ("late link at the staged name kept", "0, NULL, CREATE_NEW, FILE_ATTRIBUTE_NORMAL",
     "0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL"),
    ("failed save leaves no stage", "    if (link_session(item, stage, 1) != S_OK) {\n        DeleteFileA(stage);",
     "    if (link_session(item, stage, 1) != S_OK) {"),
    ("stage on a replaced drive kept",
     "rec->route != SHELL_PROGRAM_MANAGER && ordinary_path(rec->paths[REMOVE]))",
     "rec->route != SHELL_PROGRAM_MANAGER)"),
    ("unread link is not left unsettled", "status != PORT_OK && rec->route == SHELL_PROGRAM_MANAGER",
     "status != PORT_OK"),
    ("replaced group kept", "        if (remove && lstrcmpiA(state.backing, identity)) {",
     "        if (0) {"),
    ("folder with a user file is held",
     "            (!*keep || lstrcmpiA(entry.cFileName, leaf)))", "            0)"),
    ("failed removal keeps the uninstall item",
     "        if (result == PORT_FAILURE || result == PORT_PENDING)\n            return result;\n"
     "        if (container_held(rec, d)) {", "        if (container_held(rec, d)) {"),
    ("uninstall item kept while the group holds others", "        if (container_held(rec, d)) {",
     "        if (0) {"),
    ("uninstall item then group",
     "    if ((mask & (1UL << PRODUCT)) && !(rec->created & remove_bit) &&",
     "    if ((mask & (1UL << PRODUCT)) && 0 &&"),
    ("absent read in the sending session keeps the entry",
     "        result != PORT_FAILURE && result != PORT_PENDING)", "        1)"),
    ("a dialog between two items is waited out",
     "if (defer_run && (run_deferred == 2 || !real_shell_wait(r))) {",
     "if (defer_run && run_deferred == 2) {"),
    ("dialog closed after 30 seconds", "        if (defer_run && !real_shell_wait(r)) {",
     "        if (defer_run && progman_busy) {"),
    ("item in a wrong active group is not finished", "            run_deferred = 1;\n#ifndef",
     "            run_deferred = 0;\n#ifndef"),
    ("an item missing again at the next logon is not finished",
     "            if (work == RUN_SHELL && !run_deferred) {",
     "            if (work == RUN_SHELL) {"),
    ("dialog opened after the group was shown", "    if (defer_run && progman_dialog()) {",
     "    if (defer_run && progman_dialog() && 0) {"),
    ("an item recorded as made is read before the end",
     "                result = shell_report(result, confirm_items(r, rec, &d));",
     "                ;"),
    ("a refused item is told although the helper's removal waits",
     "    if (defer_run && run_deferred && !failed && !told)",
     "    if (defer_run && run_deferred && !told)"),
    ("a list that cannot be saved is told",
     "    if (defer_run && run_deferred && !failed && !told)",
     "    if (defer_run && run_deferred && !failed)"),
    ("work stays until the helper is gone", "                if (failed) {",
     "                if (1) {"),
    ("item in a wrong active group is not finished",
     "            if (!remove && item->name[0] && in_other_group(d, item, i) == 1)",
     "            if (0)"),
    ("a helper removed without an answer is read back",
     "        else if (!defer_run)\n            return PORT_FAILURE;",
     "        else\n            return PORT_FAILURE;"),
    ("an item missing again at the next logon is not finished",
     "            if (!remove && (unread_before & bit))",
     "            if (0)"),
    ("a dialog as the helper goes does not leave the work",
     "            if (!(rec->created & (1UL << HELPER)))\n                run_deferred = 0;",
     "            ;"),
    ("two rows of one name are told, not waited for",
     "            if (defer_run && status == PORT_FAILURE && run_deferred != 2)",
     "            if (defer_run && run_deferred != 2)"),
    ("NT 3.50: the logon run asks for no group",
     "    if (d->blind) {\n        /* The group is there", "    if (0) {\n        /* The group is there"),
    ("NT 3.50: removal from a person's group keeps their item",
     "        (stored_items(item, &own, &other, 0) < 0 || other || !(most = own)))", "        0)"),
    ("NT 3.50: a person's Read Me not stored yet is not taken by the repeat",
     "if (most && !--most)", "if (0)"),
    ("NT 3.50: removal deletes the items and asks for no group",
     "tail = command + (p + 1 - item->target);", "tail = command;"),
    ("NT 3.50: the group Setup made stays, empty in the registry too",
     "    if (remove && is_group)\n        return PORT_OK;",
     "    if (remove && is_group)\n        return execute_group(d, \"DeleteGroup\", item->group) ? PORT_OK : PORT_FAILURE;"),
    ("NT 3.50: a reinstallation adds no second Read Me",
     "stored_items(item, &own, &other, 0) >= 0 && own) {", "0) {"),
    ("NT 3.50: a stored item other than Read Me is sent",
     "if (!remove && !lstrcmpiA(item->name, \"Read Me\") && state.present &&", "if (!remove && !is_group && state.present &&"),
    ("NT 3.50: every copy of the helper goes",
     "                if (!--more)\n                    return PORT_FAILURE;\n            }", "                break;\n            }"),
    ("NT 3.50: a listed helper is sent again before a restart",
     "                if (d.blind) {", "                if (0) {"),
    ("a repair keeps another item of the name", "if (own < 2 || other)", "if (own < 2)"),
    ("a repair takes one of two away", "                unread |= !drop_doubles(&d, &rec.items[i]);", "                ;"),
    ("a repair makes an item that is gone", "                gone |= bit;\n", "                ;\n"),
    ("a repair leaves waiting work to the logon", "!shell_list_valid(r, &rec) || rec.pending ||",
     "!shell_list_valid(r, &rec) ||"),
    ("an item of Setup's own is listed again, not doubled",
     "        dde_ours = is_group || listed_command(state.command, item);", "        dde_ours = is_group;"),
    ("a group that is there takes the items, and stays", "            if (!item->name[0])\n                return PORT_NO_CHANGE;\n", ""),
    ("and is not tried again in this run",
     "        shell_unreachable ||", "        0 ||"),
    ("the logon run waits for the next logon when it cannot connect",
     "            if (defer_run && shell_unreachable) {", "            if (0) {"),
    ("helper run without DDE keeps pending",
     "            result = PORT_FAILURE;\n            goto done;\n        }\n        opened = 1;\n",
     "            rec->pending = 0;\n            real_shell_record(r, rec, sizeof(*rec), 1);\n"
     "            result = PORT_FAILURE;\n            goto done;\n        }\n        opened = 1;\n"),
    ("reverse takes a helper that was not listed yet",
     "rec->prior_pending == NO_LIST && !rec->created && same_account(rec))", "0)"),
    ("an undo leaves a person's item of the helper's name",
     "stored_items(item, &own, &other, EXACT) < 0", "stored_items(item, &own, &other, 0) < 0"),
    ("an undo leaves both items of the helper's name where one is a person's",
     "return other ? PORT_CONFLICT : own", "return own"),
    ("an undo without such a helper ends",
     "result = unlisted ? PORT_OK : real_shell_record(", "result = real_shell_record("),
    ("an undo leaves an item whose command it cannot read",
     "                shell_note(r, HELPER, PORT_FAILURE);\n                goto erase;\n",
     "                goto erase;\n"),
    ("reverse removes the created list",
     "(work == REMOVE_SHELL || rec->prior_pending == NO_LIST))", "(work == REMOVE_SHELL))"),
    ("reverse of another plan changes nothing",
     "        if (rec->transaction != transaction) {\n            result = PORT_NO_CHANGE;",
     "        if (0) {\n            result = PORT_NO_CHANGE;"),
    ("reverse keeps an earlier install's items", "        rec->added = 0;\n        rec->prior_pending = rec->pending;",
     "        rec->prior_pending = rec->pending;"),
    ("reverse removes only added items", "        mask = rec->added;", "        mask = rec->created;"),
    ("replaced item kept", "if (!listed_command(state.command, item)) {", "if (0) {"),
    ("unestablished removal holds the list",
     "    if (remove && status == PORT_CONFLICT && created >= 0)\n        status = PORT_FAILURE;\n", ""),
    ("empty list erased in another account",
     "    if (work == REMOVE_SHELL && !rec->created)\n        goto erase;\n"
     "    if (program_manager && !same_account(rec)) {\n        result = PORT_PENDING;\n        goto done;\n    }\n",
     "    if (program_manager && !same_account(rec)) {\n        result = PORT_PENDING;\n        goto done;\n    }\n"
     "    if (work == REMOVE_SHELL && !rec->created)\n        goto erase;\n"),
    ("damaged list does not hold removal", "            result = PORT_CONFLICT;\n            goto erase;",
     "            goto done;"),
    ("abandoned lock leaves the helper",
     "    if (status == PORT_PENDING)\n        real_unlock(r);\n    if (status != PORT_OK)\n        return status;",
     "    if (status != PORT_OK && status != PORT_PENDING)\n        return status;"),
    ("device item from the plan",
     "                    devices |= 1UL << k;\n", "                    ;\n"),
    ("touchpad item command", 'lstrcpyA(rec->items[TOUCHPAD].args, "/touchpad");',
     'lstrcpyA(rec->items[TOUCHPAD].args, "/calibrate");'),
    ("device type change schedules the helper",
     "        if (program_manager)\n            rec->pending = 1;\n", ""),
    ("item of a gone device type removed",
     "        if (rec->created & ~rec->wanted & (1UL << i))", "        if (0)"),
    ("device item commands", '            expected = "/touchpad";', '            expected = "";'),
    ("unacknowledged create unsettled",
     "            if (status != PORT_OK && rec->route == SHELL_PROGRAM_MANAGER) {\n"
     "                rec->unsettled |= bit;",
     "            if (0) {\n                rec->unsettled |= bit;"),
    ("absent read in the sending session keeps the entry",
     "    if (remove && status == PORT_NO_CHANGE && (rec->unsettled & bit))\n        return PORT_PENDING;\n", ""),
    ("later session settles an absent create",
     "        if (!(rec->unsettled & bit) || (sent_unsettled & bit))", "        if (1)"),
    ("later readback settles a landed create",
     "        if (status == PORT_PENDING || (!rec->items[i].name[0] && status == PORT_OK && state.present))",
     "        if (0)"),
    ("settle waits for an unacknowledged create",
     "        if (i < SETUP_SHELL_ITEMS && (rec->unsettled & (1UL << i)))\n            status = PORT_PENDING;",
     "        if (0)\n            status = PORT_PENDING;"),
    ("reset during the attempts leaves the work", "            result = retire_unwanted(r, rec, &d);\n",
     "            rec->pending = 0;\n            real_shell_record(r, rec, sizeof(*rec), 1);\n"
     "            result = retire_unwanted(r, rec, &d);\n"),
    ("unreadable published link waits", "(attr == (DWORD)-1 && !absent_error(error)))",
     "(attr == (DWORD)-1 && !absent_error(GetLastError())))"),
    ("staged uninstall link does not hold its folder", "        (void)drop_stages(&rec->items[REMOVE], rec->paths[REMOVE]);", "        ;"),
    ("vanished unread link ends its entry",
     "    if (rec->route != SHELL_PROGRAM_MANAGER)\n        rec->unsettled = 0;\n    if (work",
     "    if (rec->route != SHELL_PROGRAM_MANAGER)\n        rec->unsettled = rec->created;\n    if (work"),
    ("recorded unread link can go",
     "    if (rec->route != SHELL_PROGRAM_MANAGER)\n        rec->unsettled = 0;\n    if (work", "    if (work"),
    ("removal drops a staged link", "    if (remove && item->name[0] && !drop_stages(item, path))",
     "    if (0)"),
    ("a helper that a power cut brought back goes at its next run",
     "    if (program_manager && (work == RUN_SHELL || work == REMOVE_SHELL) &&\n        !(rec->created",
     "    if (program_manager && work == REMOVE_SHELL &&\n        !(rec->created"),
    ("a removal takes a helper that a power cut brought back",
     "    if (program_manager && (work == RUN_SHELL || work == REMOVE_SHELL) &&\n        !(rec->created",
     "    if (program_manager && work == RUN_SHELL &&\n        !(rec->created"),
    ("a person's item of the helper's name stays", "&own, &other, 0) > 0 && own && !other) {", "&own, &other, 0) > 0) {"),
    ("a removal leaves none of its items in the stored Startup group",
     "                        if (take == 1) {\n", "                        if (0) {\n"),
    ("a removal leaves none of its items in the stored Startup group",
     "(i == HELPER || i == MONITOR || (d->blind && i != PRODUCT))",
     "(i == HELPER || (d->blind && i != PRODUCT && i != MONITOR))"),
    ("NT 3.50: a removal leaves none of its items in the stored product group",
     "(i == HELPER || i == MONITOR || (d->blind && i != PRODUCT))",
     "(i == HELPER || i == MONITOR)"),
    ("NT 3.50: what stays in the group stays in the stored one",
     "if (!shared_name(item) || (stored_items(item, &own, &other, 0) > 0 && !other))", "if (1)"),
    ("NT 3.50: an item leaves the stored group before Setup's list",
     "            stored_forget(item);\n#endif\n        rec->created ^= bit;",
     "        {   rec->created ^= bit; real_shell_record(r, rec, sizeof(*rec), 1); stored_forget(item); rec->created ^= bit; }\n"
     "#endif\n        rec->created ^= bit;"),
    ("an item that leaves the stored group takes its tags along, and no other's",
     "if (group_word(data + at + 4) == slot) {", "if (0) {"),
    ("an item that leaves the stored group takes its tags along, and no other's",
     "if (group_word(data + at + 4) == slot) {", "if (group_word(data + at + 4) != 0xffffffffUL) {"),
    ("a stored group with tags that are not understood is left alone",
     "                            if (!size) {\n", "                            if (0) {\n"),
    ("a removal leaves a person's item for another copy of the program",
     "                    if (take ?\n", "                    if (0 ?\n"),
    ("NT 3.50: a removal leaves none of its items in the stored product group",
     "(moved[0] && group_text(", "(0 && group_text("),
    ("a removal leaves an item in the stored Startup group that is not listed",
     "    if (remove ? !(rec->created & bit) : (!(rec->wanted & bit) || (rec->created & bit & ~again)))",
     "    if (remove ? 0 : (!(rec->wanted & bit) || (rec->created & bit & ~again)))"),
    ("settle waits for a staged link", "            if (own_stage(&rec->items[i], rec->paths[i], stage) ||",
     "            if ((own_stage(&rec->items[i], rec->paths[i], stage) && 0) ||"),
    ("initialization failure leaves work", "d->init(&d->instance, dde_callback, APPCMD_CLIENTONLY, 0) != DMLERR_NO_ERROR",
     "d->init(&d->instance, dde_callback, APPCMD_CLIENTONLY, 0) == 0xffffffffUL"),
)


def run_shell_writer(build):
    cmd, flag, _, env = compiler()
    if flag != "/Fe":
        raise SystemExit("The shell writer fixtures require MSVC 6.0 and Windows headers.")
    cmd.remove("/Za")
    env.update(TEMP=str(build), TMP=str(build), TMPDIR=str(build))
    exe = build / "tshell.exe"

    def check(fixture):
        built = invoke(cmd + ["/I" + str(HERE.parent), str(fixture), flag + str(exe),
                              "/link", "kernel32.lib", "user32.lib", "advapi32.lib"], build, env)
        if built.returncode:
            raise SystemExit(built.stdout + built.stderr)
        return invoke([str(exe)], build, env)

    reading = check(HERE / "tshell.c")
    print(reading.stdout, end="")
    if reading.returncode:
        raise SystemExit(reading.stderr or reading.returncode)
    source = (HERE.parent / "portshell.c").read_text(encoding="ascii")
    fixture = (HERE / "tshell.c").read_text(encoding="ascii")
    altered = build / "shell-mutant.c"
    wrapper = build / "shell-fixture.c"
    wrapper.write_text(fixture.replace('"../portshell.c"', '"shell-mutant.c"'), encoding="ascii")
    for name, before, after in SHELL_WRITER_MUTATIONS:
        if source.count(before) != 1:
            raise SystemExit(f"Shell writer mutation anchor changed: {name}")
        altered.write_text(source.replace(before, after), encoding="ascii")
        reading = check(wrapper)
        if not reading.returncode or f"FAIL: {name}\n" not in reading.stdout:
            raise SystemExit(f"Shell writer mutant escaped {name}\n{reading.stdout}{reading.stderr}")
        print(f"Rejected shell writer mutant: {name}")


DDE_MUTATIONS = (
    ("a late answer is taken for the next one", "        ++owed;\n", "        ;\n", "Fresh"),
    ("a refusal is taken for a yes", "good ? 1 : -1", "1", "DMLERR_NOTPROCESSED"),
    ("a connect waits without a limit", "timed_out = GetTickCount() - began >= CONNECT_WAIT;", "timed_out = 0;",
     "progdde_timed_out()"),
    ("the end of the conversation is waited out",
     "            if (answer.wanted && !answer.came)\n                answer.came = -1;\n", "", "[Bye]"),
)


def run_dde(build):
    """Program Manager's conversation against a window of the test's own."""
    cmd, flag, _, env = compiler()
    cmd.remove("/Za")
    env.update(TEMP=str(build), TMP=str(build), TMPDIR=str(build))
    exe = build / "tprogdde.exe"

    def check(fixture):
        built = invoke(cmd + ["/I" + str(HERE.parent), str(fixture), flag + str(exe),
                              "/link", "kernel32.lib", "user32.lib"], build, env)
        if built.returncode:
            raise SystemExit(built.stdout + built.stderr)
        return invoke([str(exe)], build, env)

    reading = check(HERE / "tprogdde.c")
    print(reading.stdout, end="")
    if reading.returncode:
        raise SystemExit(reading.stderr or reading.returncode)
    source = (HERE.parent / "progdde.c").read_text(encoding="ascii")
    fixture = (HERE / "tprogdde.c").read_text(encoding="ascii")
    wrapper = build / "dde-fixture.c"
    wrapper.write_text(fixture.replace('"../progdde.c"', '"dde-mutant.c"'), encoding="ascii")
    for name, before, after, expected in DDE_MUTATIONS:
        if source.count(before) != 1:
            raise SystemExit(f"Conversation mutation anchor changed: {name}")
        (build / "dde-mutant.c").write_text(source.replace(before, after), encoding="ascii")
        reading = check(wrapper)
        if not reading.returncode or expected not in reading.stdout:
            raise SystemExit(f"Conversation mutant escaped {name}\n{reading.stdout}{reading.stderr}")
        print(f"Rejected conversation mutant: {name}")


def run_shell_fixtures(build):
    cmd, output_flag, _, env = compiler()
    if output_flag != "/Fe":
        return
    cmd.remove("/Za")  # The SDK headers require MSVC extensions.
    env.update(TEMP=str(build), TMP=str(build), TMPDIR=str(build))
    run_dde(build)
    run_shell_writer(build)
    exe = build / "trealsys.exe"
    built = invoke(cmd + [str(HERE / "trealsys.c"), output_flag + str(exe),
                          "/link", "kernel32.lib", "user32.lib", "advapi32.lib"], build, env)
    if built.returncode:
        raise SystemExit(built.stdout + built.stderr)
    reading = invoke([str(exe)], build, env)
    print(reading.stdout, end="")
    if reading.returncode:
        raise SystemExit(reading.stderr or reading.returncode)
    reject_lock_mutations(build, cmd, output_flag, env, LOCK_MUTATIONS + BOOT_LOCK_MUTATIONS)


# Each mutant names the trealsys check it must fail; the line is given where
# the expression text repeats in the fixture.
LOCK_MUTATIONS = (
    ("ignore Terminal Server namespace", 'return 1;\n    return i == size',
     'return 0;\n    return i == size', 'line 468: !strcmp(mutex_name, "Global\\\\RDCNTSetup")'),
    ("trust a foreign existing mutex owner", '!IsValidSid(owner) || !(EqualSid(owner, admins) || EqualSid(owner, system)) ||',
     '!IsValidSid(owner) ||', "line 456: real_lock(&r) != PORT_OK && !r.lock"),
    ("trust an existing null mutex DACL", '!present || !acl || !IsValidAcl(acl) || acl->AceCount != 2)\n        return 0;',
     '!present || !acl || !IsValidAcl(acl) || acl->AceCount != 2)\n        return !acl;',
     "line 452: real_lock(&r) != PORT_OK && !r.lock"),
    ("ignore an abandoned wait", 'return waited == WAIT_ABANDONED ? PORT_PENDING : PORT_OK;',
     'return PORT_OK;', "real_lock(&r) == PORT_PENDING && r.lock"),
    ("ANSI path of a folder outside the code page",
     "            return 1;\n    return 0;\n}\n\nstatic int lock_global",
     "            return 1;\n    return 1;\n}\n\nstatic int lock_global",
     "real_open(&r, SETUP_NT34) == 1"),
    ("omit mutex DACL", 'CreateMutexA(&attributes, FALSE, name)',
     'CreateMutexA(NULL, FALSE, name)', "mutex_aces == 2 && mutex_trustees == 3"),
)


BOOT_LOCK_MUTATIONS = (
    ("take the shell list of NT 3.1 for another shell", "return !*command || *command == L',';", "return !*command;",
     "r.shell == SHELL_PROGRAM_MANAGER"),
    ("take any name that begins with the shell's", "return !*command || *command == L',';", "return 1;",
     "r.shell == SHELL_UNKNOWN"),
    ("accept a timeout with a failed close",
     "    if (!CloseHandle(mutex))\n        return PORT_FAILURE;\n", "    CloseHandle(mutex);\n",
     "real_lock(r) == PORT_FAILURE && !r->lock"),
    ("ignore the release result", "ok = ReleaseMutex(s->lock) != 0;", "ReleaseMutex(s->lock);",
     "releases == 2 && closes == 2"),
    ("ignore the close result", "        if (!CloseHandle(s->lock))\n            ok = 0;\n",
     "        CloseHandle(s->lock);\n", "releases == 3 && closes == 3"),
    ("skip the close after a failed release",
     "        ok = ReleaseMutex(s->lock) != 0;\n        if (!CloseHandle(s->lock))\n            ok = 0;\n",
     "        ok = ReleaseMutex(s->lock) != 0 && CloseHandle(s->lock);\n",
     "releases == 2 && closes == 2"),
)


def run_lock_fixture(build):
    """Run the Setup lock fixture and reject the checked lock path mutations."""
    cmd, output_flag, _, env = compiler()
    cmd.remove("/Za")  # The SDK headers require MSVC extensions.
    env.update(TEMP=str(build), TMP=str(build), TMPDIR=str(build))
    exe = build / "trealsys.exe"
    built = invoke(cmd + [str(HERE / "trealsys.c"), output_flag + str(exe),
                          "/link", "kernel32.lib", "user32.lib", "advapi32.lib"], build, env)
    if built.returncode:
        raise SystemExit(built.stdout + built.stderr)
    reading = invoke([str(exe)], build, env)
    print(reading.stdout, end="")
    if reading.returncode:
        raise SystemExit(reading.stderr or reading.returncode)
    reject_lock_mutations(build, cmd, output_flag, env, BOOT_LOCK_MUTATIONS)


PROBE = ROOT / "tests" / "guests" / "a1-boot-readings" / "a1probe.c"

PROBE_MUTATIONS = (
    ("drop the keeper release teardown error",
     "        kept = PORT_FAILURE;\n        teardown_error = 1;\n", "        kept = PORT_FAILURE;\n"),
    ("drop the control close teardown error",
     " recovery returns. */\n        teardown_error = 1;\n", " recovery returns. */\n"),
)


CALKEEP_MUTATIONS = (
    ("drop the fits of a driver that stays", "        if (!(drivers & k->driver))\n            continue;\n", "",
     "a driver that stays keeps its fits"),
    ("overwrite a newer fit", "            move_tree(root, from, to, 1, forget);",
     "            move_tree(root, from, to, 0, forget);",
     "a newer fit is not overwritten"),
    ("create a removed service's key",
     "!stays(root, k->service) || !there(root, k->parameters))", "0)",
     "no key of a removed service is created"),
    ("forget the copy of an unfinished change", "    if (forget)\n        drop(root, from, 0);",
     "    drop(root, from, 0);", "an unfinished change keeps the copy"),
    ("put a fit ahead of Parameters", "!stays(root, k->service) || !there(root, k->parameters))",
     "!stays(root, k->service))", "nothing is put back before Parameters is made"),
    ("delete what was not copied", "    if (!copy_tree(root, from, to, keep, 0))\n        return 0;\n",
     "    copy_tree(root, from, to, keep, 0);\n", "and its source stays"),
)


def run_calkeep(build):
    """The saved calibrations moved aside and back, against a real registry."""
    cmd, output_flag, _, env = compiler()
    if output_flag != "/Fe":
        return
    cmd.remove("/Za")  # The SDK headers require MSVC extensions.
    env.update(TEMP=str(build), TMP=str(build), TMPDIR=str(build))
    source = (HERE.parent / "calkeep.c").read_text(encoding="ascii")
    for mutation in (None,) + CALKEEP_MUTATIONS:
        kept = HERE.parent / "calkeep.c"
        if mutation:
            if source.count(mutation[1]) != 1:
                raise SystemExit(f"{mutation[0]}: expected one mutation site")
            kept = build / "calkeep-mutant.c"
            kept.write_text(source.replace(mutation[1], mutation[2]), encoding="ascii")
        exe = build / "tcalkeep.exe"
        built = invoke(cmd + ["/I" + str(HERE.parent), str(HERE / "tcalkeep.c"), str(kept),
                              output_flag + str(exe), "/link", "kernel32.lib", "advapi32.lib"],
                       build, env)
        if built.returncode:
            raise SystemExit(built.stdout + built.stderr)
        reading = invoke([str(exe)], build, env)
        if not mutation:
            print(reading.stdout, end="")
            if reading.returncode:
                raise SystemExit(reading.stderr or reading.returncode)
        elif reading.returncode != 1 or "FAIL " + mutation[3] not in reading.stdout:
            raise SystemExit(f"{mutation[0]}: named check did not fail\n{reading.stdout}")
        else:
            print(f"Rejected {mutation[0]}")


def run_probe_fixture(build):
    """Run the guest probe cleanup reporting on the host and its mutations."""
    cmd, output_flag, _, env = compiler()
    if output_flag != "/Fe":
        return
    cmd.remove("/Za")  # The SDK headers require MSVC extensions.
    env.update(TEMP=str(build), TMP=str(build), TMPDIR=str(build))
    source = PROBE.read_text(encoding="ascii")
    for mutation in (None,) + PROBE_MUTATIONS:
        name = mutation[0] if mutation else None
        probe = PROBE
        if mutation:
            if source.count(mutation[1]) != 1:
                raise SystemExit(f"{name}: expected one probe mutation site")
            probe = build / "a1probe-mutant.c"
            probe.write_text(source.replace(mutation[1], mutation[2]), encoding="ascii")
        exe = build / "ta1probe.exe"
        built = invoke(cmd + [f'/DTEST_PROBE_SOURCE="{probe.as_posix()}"',
                              "/I" + str(HERE.parent), str(HERE / "ta1probe.c"),
                              output_flag + str(exe), "/link", "kernel32.lib", "user32.lib",
                              "advapi32.lib"], build, env)
        if built.returncode:
            raise SystemExit(built.stdout + built.stderr)
        reading = invoke([str(exe)], build, env)
        if not mutation:
            print(reading.stdout, end="")
            if reading.returncode:
                raise SystemExit(reading.stderr or reading.returncode)
            continue
        if reading.returncode != 1 or "teardown_error == 1" not in reading.stdout:
            raise SystemExit(f"{name}: expected a probe fixture failure\n{reading.stdout}")
        print(f"Rejected {name}")


def reject_lock_mutations(build, cmd, output_flag, env, mutations):
    source = (HERE.parent / "realsys.c").read_text(encoding="ascii")
    changed = build / "system-mutant.c"
    exe = build / "system-mutant.exe"
    for name, before, after, expected in mutations:
        if source.count(before) != 1:
            raise SystemExit(f"{name}: expected one mutation site")
        changed.write_text(source.replace(before, after), encoding="ascii")
        built = invoke(cmd + ['/DTEST_SYSTEM_SOURCE="system-mutant.c"', "/I" + str(build),
                              "/I" + str(HERE.parent), str(HERE / "trealsys.c"),
                              output_flag + str(exe), "/link", "kernel32.lib",
                              "user32.lib", "advapi32.lib"], build, env)
        require_built(built, name)
        reading = invoke([str(exe)], build, env)
        if reading.returncode != 1 or not any(
                line.startswith("FAIL line ") and expected in line
                for line in reading.stdout.splitlines()):
            raise SystemExit(f"{name}: named check {expected!r} did not fail\n{reading.stdout}")
        print(f"Rejected {name}")


def run_setup_log(build):
    """The detail lines of RDCHINST.LOG (setuplog.c)."""
    cmd, output_flag, include_flag, env = compiler()
    if output_flag != "/Fe":
        return
    cmd.remove("/Za")  # The fixture includes the Windows headers.
    env.update(TEMP=str(build), TMP=str(build), TMPDIR=str(build))
    setup = HERE.parent
    sources = [HERE / "tsetuplog.c", HERE / "tlogflow.c", HERE / "fakesys.c",
               *(setup / name for name in ("setuplog.c", "setupplan.c", "setupapply.c"))]
    # Not "setup" in the name: Windows would ask to run it as an installer.
    exe = build / "tlog.exe"
    built = invoke(cmd + [include_flag + str(setup), include_flag + str(HERE), *map(str, sources),
                          output_flag + str(exe), "/link", "user32.lib", "advapi32.lib"], build, env)
    if built.returncode:
        raise SystemExit(built.stdout + built.stderr)
    reading = invoke([str(exe)], build, env)
    print(reading.stdout, end="")
    if reading.returncode:
        raise SystemExit(reading.stderr or reading.returncode)


def run_entry(build):
    cmd, output_flag, include_flag, env = compiler()
    if output_flag != "/Fe":
        return
    cmd.remove("/Za")  # The fixture includes the Windows headers.
    env.update(TEMP=str(build), TMP=str(build), TMPDIR=str(build))
    setup = HERE.parent
    sources = [HERE / "tentry.c", *(setup / name for name in
               ("setupplan.c", "setupapply.c", "setupargs.c"))]
    for console in (0, 1):
        exe = build / f"tentry-{console}.exe"
        built = invoke(cmd + [include_flag + str(setup), f"/DSETUP_CONSOLE={console}",
                              *map(str, sources), output_flag + str(exe), "/link",
                              "user32.lib"], build, env)
        if built.returncode:
            raise SystemExit(built.stdout + built.stderr)
        reading = invoke([str(exe)], build, env)
        print(reading.stdout, end="")
        if reading.returncode:
            raise SystemExit(reading.stderr or reading.returncode)


FILE_ROUTE_MUTATIONS = (
    ("look for a touch driver's second name in the kit", 0x400,
     "        name = \"RDCTSER.SYS\";", "        ;"),
    ("look for the USB touch driver's second name in the kit", 0x400,
     "            name = setup_hosted[i].package;", "            ;"),
    ("keep the security descriptor in the order NTFS returns", 0x10080,
     "length ? length : capacity) &&\n                   canonical_security(im);",
     "length ? length : capacity) != 0;"),
    ("leave the owner out of the image", 0x60000000,
     "    at[2] = from->Owner;", "    at[2] = 0;"),
    ("leave the rights out of the image", 0x60000000,
     "    at[1] = from->Dacl;", "    at[1] = 0;"),
    ("keep the mark of a SACL that is not there", 0x10080,
     "        to->Control &= ~(SE_SACL_PRESENT | SE_SACL_DEFAULTED);", "        ;"),
    ("skip absent creation", 0x10080,
     "if (matching(s, before))",
     "if (matching(s, before) || before->presence == STATE_ABSENT)"),
    ("skip unlink in owned replacement and removal", 0x10400,
     "    if (status == PORT_OK && target != INVALID_HANDLE_VALUE) {\n"
     "        status = unlink_handle(set, target, path);",
     "    if (0) {\n        status = unlink_handle(set, target, path);"),
    ("accept a foreign file image", 0x10001,
     "if (!matching(&live, before))",
     "if (0)"),
    ("accept an alternate stream", 0x10002,
     "stream.dwStreamAttributes) {\n            status = PORT_CONFLICT;",
     "stream.dwStreamAttributes) {\n            status = PORT_OK;"),
    ("accept a second hard link", 0x10004,
     " || info.nNumberOfLinks > 1",
     ""),
    ("follow a reparse point", 0x10008,
     "lstrcmpiA(leaf_of(path), info.cFileName) || (info.dwFileAttributes & REPARSE) ||",
     "lstrcmpiA(leaf_of(path), info.cFileName) ||"),
    ("accept a short alias", 0x10010,
     "return lstrcmpiA(leaf_of(path), info.cFileName) || (info",
     "return (info"),
    ("omit the interruption proof", 0x10400,
     "status = write_proof(r, o, &bind, path, before, s);",
     "status = PORT_OK;"),
    ("skip the stage volume flush", 0x40160100,
     "return flush_volume(path) == PORT_OK && stage_matches(r, o, path, s) ?",
     "return stage_matches(r, o, path, s) ?"),
    ("request destination security on FAT", 0x10080,
     "if (ok && ntfs) {\n        struct file_image installed;",
     "if (ok) {\n        struct file_image installed;"),
    ("omit security on a new NTFS file", 0x10080,
     "if (ok && ntfs) {\n        struct file_image installed;",
     "if (ok && ntfs && !im->meta.size) {\n        struct file_image installed;"),
    ("alter an installed descriptor", 0x10800,
     "im->meta.security = installed.meta.security;",
     "im->meta.security = installed.meta.security; im->security[im->meta.security - 1] ^= 1;"),
    ("permit replace-existing publication", 0x20200,
     "rename.length = (n - 1) * sizeof(WCHAR);",
     "rename.length = (n - 1) * sizeof(WCHAR); rename.replace = TRUE;"),
    ("drop the plan identity from the binding", 0x20001,
     "        b.transaction = head->transaction;\n        b.serial = head->serial;\n        b.checksum = head->checksum;\n",
     ""),
    ("remove an unverified stage at plan close", 0x420004,
     "enum setup_status status = remove_checked(r, o, name, to);",
     "enum setup_status status = delete_path(name) ? PORT_OK : PORT_PENDING;"),
    ("skip route retirement at plan close", 0x11000,
     "    if (s == STORE_PLAN && retire_route(ctx) != PORT_OK)\n        return PORT_FAILURE;\n",
     ""),
    ("advertise the file route unconditionally", 0x20008,
     "    if (route_qualified(r)) {\n        p->replace_checked",
     "    if (1) {\n        p->replace_checked"),
    ("advertise NTFS without the security privilege", 0x20008,
     "(r->fs != FS_NTFS || security_privilege())",
     "1"),
    ("admit HPFS to the file route", 0x20010,
     '!lstrcmpiA(fs, "FAT32")) ? PORT_OK : PORT_PENDING;',
     '!lstrcmpiA(fs, "FAT32") || !lstrcmpiA(fs, "HPFS")) ? PORT_OK : PORT_PENDING;'),
    ("omit the SACL from file descriptors", 0x14000,
     "return SEC | SACL_SECURITY_INFORMATION | (r->os_major >= 6",
     "return SEC | (r->os_major >= 6"),
    ("omit the mandatory label on NT 6.x", 0x20040,
     "(r->os_major >= 6 ? LABEL_SECURITY : 0)",
     "0"),
    ("leave the copy a cut left when the plan closes", 0x30800,
     "i < 4 && loaded_driver(r, o->name); ++i)",
     "i < 0 && loaded_driver(r, o->name); ++i)"),
    ("unlink before the stage is held", 0x20180,
     "    if (status == PORT_OK && s->presence == STATE_PRESENT)\n"
     "        status = open_checked(r, o, stage, s, &staged);\n",
     "    if (status == PORT_OK && target != INVALID_HANDLE_VALUE && s->presence == STATE_PRESENT) {\n"
     "        status = write_proof(r, o, &bind, path, before, s);\n"
     "        if (status == PORT_OK)\n"
     "            status = unlink_handle(set, target, path);\n"
     "        target = INVALID_HANDLE_VALUE;\n    }\n"
     "    if (status == PORT_OK && s->presence == STATE_PRESENT)\n"
     "        status = open_checked(r, o, stage, s, &staged);\n"),
    ("accept immediate stream EOF", 0x20400,
     "            if (seen || !size)\n                status = PORT_OK;",
     "            status = PORT_OK;"),
    ("ignore the data stream size", 0x20800,
     "if (stream.Size.HighPart || stream.Size.LowPart != size)\n            break;",
     "if (stream.Size.HighPart)\n            break;"),
    ("accept an ancestor reported as a reparse point by handle", 0x21000,
     "else if (!(info.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) ||\n                 (info.dwFileAttributes & REPARSE))",
     "else if (!(info.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY))"),
    ("hold the legacy RDCHIDI image on NT 3.1 to 4.0", 0x60000,
     "     * NT 3.1 export, so its unlink and rename act on checked handles. */\n",
     "     * NT 3.1 export, so its unlink and rename act on checked handles. */\n"
     "    if (before->presence == STATE_PRESENT && r->family == SETUP_NT34 &&\n"
     "        !lstrcmpiA(o->name, SETUP_HIDI_IMAGE))\n        return PORT_CONFLICT;\n"),
    ("refuse a link-tracking object ID", 0xA0000,
     "if (stream.dwStreamId == BACKUP_OBJECT_ID && !object_id && !stream.dwStreamNameSize) {",
     "if (0) {"),
    ("accept extended attributes as metadata", 0xA0000,
     "stream.dwStreamId == BACKUP_OBJECT_ID && !object_id",
     "(stream.dwStreamId == BACKUP_OBJECT_ID || stream.dwStreamId == BACKUP_EA_DATA) && !object_id"),
    ("accept a second object ID", 0xA0000,
     "BACKUP_OBJECT_ID && !object_id && !stream.dwStreamNameSize",
     "BACKUP_OBJECT_ID && !stream.dwStreamNameSize"),
    ("unlink a read-only image", 0x120000,
     "status = im.meta.attributes & FILE_ATTRIBUTE_READONLY ? PORT_PENDING : PORT_OK;",
     "status = PORT_OK;"),
    ("stage a read-only image", 0x120000,
     "        if (im.meta.attributes & FILE_ATTRIBUTE_READONLY) {",
     "        if (0) {"),
    ("plan over a read-only file", 0x120000,
     "!(attrs & FILE_ATTRIBUTE_READONLY) ? PORT_OK : PORT_PENDING;",
     "1 ? PORT_OK : PORT_PENDING;"),
    ("close a plan whose retirement is incomplete", 0x420000,
     "    if (status == PORT_OK && failures)\n",
     "    if (0)\n"),
    ("fail retirement on a foreign temporary", 0x820000,
     "    if (status != PORT_OK && status != PORT_CONFLICT)\n        ++*failures;\n}",
     "    if (status != PORT_OK)\n        ++*failures;\n}"),
    ("delete a leftover temporary by name at staging", 0x820000,
     "if (!temp_name(path, temp) || discard_temporary(r, temp, im, ntfs) != PORT_OK)",
     "if (!temp_name(path, temp) || !delete_path(temp))"),
    ("delete a stage temporary by name at retirement", 0x820000,
     "discard_temporary(r, temp, im, ntfs) : PORT_PENDING;",
     "(im && delete_path(temp) ? PORT_OK : discard_temporary(r, temp, im, ntfs)) : PORT_PENDING;"),
    ("compare the data of a cut stage temporary", 0x11000,
     "(!ntfs || private_object(r, temp, 0, ntfs) || image_security(r, h, im));",
     "!info.nFileSizeLow && (!ntfs || private_object(r, temp, 0, ntfs) || image_security(r, h, im));"),
    ("accept a stage temporary larger than the image", 0x820000,
     "ok = info.nFileSizeLow <= im->meta.size &&",
     "ok = 1 &&"),
    ("refuse a stage temporary with the image descriptor", 0x11000,
     " || image_security(r, h, im));",
     ");"),
    ("skip the ancestor hold", 0x10080,
     "    status = hold_path(r, path, &held);\n    if (status != PORT_OK) {\n        if (s->presence",
     "    held.count = 0;\n    status = PORT_OK;\n    if (status != PORT_OK) {\n        if (s->presence"),
)


def run_file_routes(build):
    run_file_fixture(build)
    if compiler()[1] == "/Fe":
        side_by_side(build, FILE_ROUTE_MUTATIONS, lambda folder, mutation: run_file_fixture(
            folder, mutation + ("portfile.c",)))


def run_file_fixture(build, mutation=None):
    cmd, output_flag, _, env = compiler()
    if output_flag != "/Fe":
        return
    cmd.remove("/Za")  # The fixture includes the Windows headers.
    env.update(TEMP=str(build), TMP=str(build), TMPDIR=str(build))
    exe = build / "tportfile.exe"
    if mutation:
        name, case, before, after, target = mutation
        source = (HERE.parent / target).read_text(encoding="ascii")
        if source.count(before) != 1:
            raise SystemExit(f"{name}: expected one mutation site in {target}")
        macro = "TEST_FILE_SOURCE" if target == "portfile.c" else "TEST_REG_SOURCE"
        (build / target).write_text(source.replace(before, after), encoding="ascii")
        cmd += ["/I" + str(build), "/I" + str(HERE.parent), f'/D{macro}="{target}"']
    built = invoke(cmd + ["/Gs999999", str(HERE / "tportfile.c"),
                          str(HERE.parent / "setupplan.c"), output_flag + str(exe),
                          "/link", "/entry:FileTestEntry", "/subsystem:console",
                          "kernel32.lib", "advapi32.lib", "user32.lib"],
                   build, env)
    require_built(built, mutation[0] if mutation else None)
    reading = invoke([str(exe)], build, env)
    if mutation:
        expected = case if target == "portfile.c" else 0x100000 << case
        if reading.returncode != expected:
            raise SystemExit(f"{name}: expected exit {expected:#x}, got {reading.returncode:#x}")
        print(f"Rejected {name}", flush=True)
        return
    if reading.returncode:
        raise SystemExit(f"tportfile exited with status {reading.returncode}")
    print("File port fixtures passed")


# Each mutant names the cases ("row case") that must fail. A run counts
# only when the fixture reached its completion line.
BOTH = ("nt40", "nt31")


def rows(*cases, only=BOTH):
    return tuple(f"{row} {case}" for row in only for case in cases)


FILE_SWAP_MUTATIONS = (
    ("count the moved running file's name one character short",
     ("nt40 running-program-removed",),
     "        rename.length = (k - 1) * sizeof(WCHAR);\n        rename.root = root != INVALID_HANDLE_VALUE ? root : held->dir[held->count - 2];",
     "        rename.length = (k - 2) * sizeof(WCHAR);\n        rename.root = root != INVALID_HANDLE_VALUE ? root : held->dir[held->count - 2];"),
    ("hold every legacy image replacement", rows("upgrade", "uninstall", "first-placement-rollback"),
     "     * NT 3.1 export, so its unlink and rename act on checked handles. */\n",
     "     * NT 3.1 export, so its unlink and rename act on checked handles. */\n"
     "    if (before->presence == STATE_PRESENT && r->family == SETUP_NT34 &&\n"
     "        !lstrcmpiA(o->name, SETUP_TOUCH_IMAGE))\n        return PORT_CONFLICT;\n"),
    ("publish over a file that appears in the empty name", rows("appearing-file-kept") +
     ("nt31 first-placement-keeps-appearing-file",),
     "rename.length = (n - 1) * sizeof(WCHAR);",
     "rename.length = (n - 1) * sizeof(WCHAR); rename.replace = TRUE;"),
    ("unlink a target that no longer matches", rows("swap-before-replacement", "swap-before-removal"),
     "        else\n            status = PORT_CONFLICT;\n    }\n    if (status == PORT_OK)\n"
     "        *checked = h;",
     "        else\n            status = PORT_OK;\n    }\n    if (status == PORT_OK)\n"
     "        *checked = h;"),
    ("change a legacy image the journal did not save", rows("unsaved-upgrade-held", "unsaved-removal-held"),
     "    if (before->presence == STATE_PRESENT) {\n        if (!valid_token(o, before) ||",
     "    if (0) {\n        if (!valid_token(o, before) ||"),
    ("trust a damaged saved copy", rows("damaged-copy-upgrade-held", "damaged-copy-removal-held"),
     "            read_backup(backup, &im) != PORT_OK || !verify_image(o, before, &im))",
     "            read_backup(backup, &im) != PORT_OK)"),
    ("retire a temporary without holding its folder", rows("temporary-folder-held"),
     "    status = hold_path(r, temp, &held);\n    if (status == PORT_OK) {",
     "    held.count = 0;\n    status = PORT_OK;\n    if (status == PORT_OK) {"),
    ("unlink without the interruption proof", rows("interrupted-forward", "interrupted-reverse"),
     "status = write_proof(r, o, &bind, path, before, s);", "status = PORT_OK;"),
    ("keep the stages and proofs at plan close", rows("upgrade"),
     "    if (s == STORE_PLAN && retire_route(ctx) != PORT_OK)\n        return PORT_FAILURE;\n", ""),
    ("write the shell list over its newest slot", ("nt31 shell-list-earlier-slot-kept",),
     "        result = write_in_place(r, path[newest == 0], slot, slot_size);",
     "        result = write_in_place(r, path[newest == 1], slot, slot_size);"),
    ("accept a torn shell list slot", ("nt31 shell-list-earlier-slot-kept",),
     "        if (check != ~crc(MAXDWORD, slot, size + 4)) {", "        if (0) {"),
    ("erase only the newest shell list slot", ("nt31 shell-list-erased",),
     "        result = delete_path(path[i]) && delete_path(path[1 - i]) &&",
     "        result = delete_path(path[1 - i]) &&"),
)


def run_file_swap_fixture(build, mutation=None):
    """The real file port over an in-memory volume: legacy image routes."""
    cmd, output_flag, _, env = compiler()
    if output_flag != "/Fe":
        return
    cmd.remove("/Za")  # The fixture includes the Windows headers.
    directory = build / ("file-swap-" + str(len(list(build.glob("file-swap-*")))))
    directory.mkdir()
    exe = directory / "tfileswap.exe"
    if mutation:
        name, cases, before, after = mutation
        source = (HERE.parent / "portfile.c").read_text(encoding="ascii")
        if source.count(before) != 1:
            raise SystemExit(f"{name}: expected one mutation site in portfile.c")
        (directory / "portfile.c").write_text(source.replace(before, after), encoding="ascii")
        cmd += ["/I" + str(directory), "/I" + str(HERE.parent), '/DTEST_FILE_SOURCE="portfile.c"']
    built = invoke(cmd + [str(HERE / "tfileswap.c"), str(HERE.parent / "setupplan.c"),
                          output_flag + str(exe),
                          "/link", "/subsystem:console", "kernel32.lib", "advapi32.lib",
                          "user32.lib"], directory, env)
    require_built(built, mutation[0] if mutation else None)
    reading = invoke([str(exe)], directory, env)
    completed = "tfileswap done:" in reading.stdout
    failed = {line[5:].strip() for line in reading.stdout.splitlines() if line.startswith("FAIL ")}
    if not completed or reading.returncode not in (0, 1):
        raise SystemExit(f"tfileswap{' (' + name + ')' if mutation else ''} ended abnormally "
                         f"with status {reading.returncode:#x}\n{reading.stdout}")
    if mutation:
        missing = [case for case in cases if case not in failed]
        if reading.returncode != 1 or missing:
            raise SystemExit(f"{name}: cases not failed: {missing}\n{reading.stdout}")
        print(f"Rejected {name}", flush=True)
        return
    if reading.returncode or failed:
        raise SystemExit(f"tfileswap failed:\n{reading.stdout}")
    print("Legacy file route fixtures passed")


REAL_FILE_ROUTE_MUTATIONS = (
    ("omit the interruption proof under APPLY", "run < 8",
     "status = write_proof(r, o, &bind, path, before, s);", "status = PORT_OK;"),
    ("skip route retirement under APPLY", "!model_route_litter()",
     "    if (s == STORE_PLAN && retire_route(ctx) != PORT_OK)\n        return PORT_FAILURE;\n", ""),
)


def run_real_file_route(build, mutation=None):
    """APPLY with the real file port and stores on the modeled volume."""
    cmd, output_flag, include_flag, env = compiler()
    if output_flag != "/Fe":
        return
    cmd.remove("/Za")  # The file model includes the Windows headers.
    directory = build / ("real-file-mutant" if mutation else "real-file-route")
    directory.mkdir(exist_ok=True)
    env.update(TEMP=str(directory), TMP=str(directory), TMPDIR=str(directory))
    exe = directory / "real-file-route.exe"
    args = cmd + ["/DREAL_FILE_FIXTURE"]
    if mutation:
        name, assertion, before, after = mutation
        source = (HERE.parent / "portfile.c").read_text(encoding="ascii")
        if source.count(before) != 1:
            raise SystemExit(f"{name}: expected one mutation site in portfile.c")
        (directory / "portfile.c").write_text(source.replace(before, after), encoding="ascii")
        args += [include_flag + str(directory), '/DTEST_FILE_SOURCE="portfile.c"']
    args.append(include_flag + str(HERE.parent))
    args += [str(HERE / f) for f in ("tapply.c", "fakesys.c", "tfileapply.c")]
    args += [str(HERE.parent / f) for f in ("setupplan.c", "setupapply.c")]
    args += [output_flag + str(exe), "/link", "advapi32.lib", "user32.lib"]
    built = invoke(args, directory, env)
    if built.returncode:
        raise SystemExit(built.stdout + built.stderr)
    reading = invoke([str(exe), "real-file-route"], directory, env)
    if mutation:
        if reading.returncode != 1 or not any(
                line.startswith("FAIL fixture real_file_route line ") and line.endswith(assertion)
                for line in reading.stdout.splitlines()):
            raise SystemExit(f"{name}: rejection missing\n{reading.stdout}{reading.stderr}")
        print(f"Rejected {name}", flush=True)
        return
    print(reading.stdout, end="")
    if reading.returncode:
        raise SystemExit(f"real file route through APPLY exited with status {reading.returncode}")


def run_real_file_routes(build):
    run_real_file_route(build)
    side_by_side(build, REAL_FILE_ROUTE_MUTATIONS, run_real_file_route)


def run_calibration_fixture(build):
    cmd, output_flag, include_flag, env = compiler()
    if output_flag != "/Fe":
        return
    cmd.remove("/Za")
    directory = build / "calibration-finish"
    directory.mkdir()
    env.update(TEMP=str(directory), TMP=str(directory), TMPDIR=str(directory))
    client = ROOT / "src" / "win32" / "calcli"
    store = ROOT / "src" / "core" / "store"
    source = (client / "calmain.c").read_text(encoding="ascii")
    load = re.search(r"^static int setup_command_load\(.*?^\}", source, re.M | re.S).group()
    parent = (HERE.parent / "setupcal.c").read_text(encoding="ascii")
    record = (HERE.parent / "calrecord.c").read_text(encoding="ascii")
    exe = directory / "calibration-finish.exe"
    args = cmd + ["/Gy", "/DREAL_FINISH_FIXTURE", include_flag + str(directory),
                  include_flag + str(HERE.parent)]
    args += [include_flag + str(ROOT / p) for p in
             ("src/core/calib", "src/core/status", "src/core/store", "src/include", "src/win32/store")]
    args += [str(HERE / f) for f in ("tapply.c", "fakesys.c", "tcalfinish.c")]
    args += [str(HERE.parent / f) for f in ("setupplan.c", "setupapply.c")]
    args += [str(client / name) for name in ("calflow.c", "calstore.c")]
    args += [str(path) for path in sorted(store.glob("*.c"))]
    args += [str(ROOT / path) for path in (
        "src/core/calib/calib.c", "src/core/diag/rdchdiag.c", "src/win32/store/winreg.c",
        "src/win32/store/winfile.c", "src/win32/rdchmon/serialwire.c")]
    args += [output_flag + str(exe), "/link", "/opt:ref", "advapi32.lib", "user32.lib"]

    def read(parent_source, load_source, record_source, mutant=None):
        for name, text in (("finish-parent.h", parent_source), ("finish-load.h", load_source),
                           ("finish-record.h", record_source)):
            (directory / name).write_text(text, encoding="ascii")
        built = invoke(args, directory, env)
        require_built(built, mutant)
        return invoke([str(exe), "calibration-finish"], directory, env)

    for name, parent_source, load_source, record_source, modern in (
        ("wrong witness source", parent, load,
         record.replace("c->system->os_major < 5 && (scope & CMP_HOSTED)",
                        "c->system->os_major < 5 && (scope & (CMP_HOSTED | CMP_HIDI))"), 0),
        ("missing Run witness recheck", parent,
         load.replace("if (!setup_calibration_permitted(c->record.work, *boot))",
                      "if (!step->permit)"), record, 0),
        ("skipped queue advancement", parent.replace(
            "setup_calibration_advance(&record.apply, work, &record.stamp)", "0"),
         load, record, 1),
        ("skipped publication", parent.replace("if (r->os_major >= 5 && real_calrecord_admit(&record))",
                                              "if (0)"), load, record, 1),
    ):
        reading = read(parent_source, load_source, record_source, name)
        if reading.returncode != 1 or not any(
            line.startswith("FAIL fixture queued_finish_progress line ") and
            f"calibration_finish_fixture(&apply, &work, {modern})" in line
            for line in reading.stdout.splitlines()
        ):
            raise SystemExit(f"{name}: missing adapter fixture failure\n{reading.stdout}{reading.stderr}")
        print(f"Rejected {name} in calibration finish adapter")
    reading = read(parent, load, record)
    print(reading.stdout, end="")
    if reading.returncode:
        raise SystemExit(f"calibration finish adapter exited with status {reading.returncode}")


LEGACY_RESTART_TAG_EDIT = ("            !cfg->dwTagId &&\n", "")


LEGACY_RELEASE_MUTATIONS = (
    ("check only stopped state at legacy RDCHIDI activation",
     "legacy activation with enabled SCM Start",
     "(legacy_release || legacy_activation) ? legacy_platform_released(manager)",
     "legacy_release ? legacy_platform_released(manager)"),
    ("legacy release left pending", "legacy released I2C",
     "if (legacy_release)\n            return PORT_OK;",
     "if (legacy_release)\n            return PORT_PENDING;"),
    ("legacy release ignores SCM Start", "legacy release with enabled SCM Start",
     "query.config.dwStartType != SERVICE_DISABLED || live.dwCurrentState == SERVICE_RUNNING",
     "live.dwCurrentState == SERVICE_RUNNING"),
    ("legacy release ignores registry Start", "legacy release with enabled registry Start",
     "size == sizeof(start) && start == SERVICE_DISABLED", "size == sizeof(start)"),
    ("legacy release ignores registry type", "legacy release with untyped registry Start",
     "type == REG_DWORD && size == sizeof(start)", "size == sizeof(start)"),
    ("legacy activation ignores SCM Tag", "legacy activation with nonzero SCM Tag",
     *LEGACY_RESTART_TAG_EDIT),
    ("a bus driver that is still starting passes", "a bus driver that is still starting",
     "        bus = result == PORT_OK;", "        bus = result != PORT_CONFLICT;"),
    ("a bus driver that did not start passes", "a bus driver that did not start",
     "            if (stopped) {\n                CloseServiceHandle(stopped);",
     "            if (0 && stopped) {\n                CloseServiceHandle(stopped);"),
)


BOOT_FACT_MUTATIONS = (
    ("skip boot preparation before APPLY facts", "APPLY waits for boot preparation before facts",
     "if (r->request && p->restart.prepare_boot)",
     "if (0 && r->request && p->restart.prepare_boot)"),
    ("prepare boot before preview facts", "preview gathers facts without boot preparation",
     "if (!facts_family(r) || (r->request && r->request->mode == SETUP_PREVIEW)) {",
     "if (!facts_family(r)) {"),
)


BOOT_MUTATIONS = (
    ("use the calibration key for the Setup boot witness", 0x42000000,
     'WITNESS_PARENT "\\\\" SETUP_BOOT_KEY,\n                            SETUP_BOOT_KEY, 1)',
     'WITNESS_PARENT "\\\\" CALIBRATION_KEY,\n                            CALIBRATION_KEY, 1)',
     "portfile.c"),
    ("disable the no-UUID Setup boot fallback", 0x44000000,
     "SETUP_BOOT_KEY, 1);", "SETUP_BOOT_KEY, 0);", "portfile.c"),
    ("use the local fallback for the calibration witness", 0x48000000,
     "CALIBRATION_KEY, 0);", "CALIBRATION_KEY, 1);", "portfile.c"),
    ("hold all legacy tokens", "legacy preview reads the same boot",
     'return *id ? PORT_OK : PORT_PENDING;', 'return PORT_PENDING;', "portboot.c"),
    ("limit the legacy token to NT 4 and earlier", "NT 5 APPLY establishes a new boot token",
     'if (sys->os_major < 6) {', 'if (sys->os_major < 5) {', "portboot.c"),
    ("establish during a read", "empty preview does not establish a token",
     'real_setup_boot_witness(sys, 0)', 'real_setup_boot_witness(sys, 1)', "portboot.c"),
    ("answer a first preview with pending work", "empty preview does not establish a token",
     'if (!*id && sys->request &&', 'if (0 && sys->request &&', "portboot.c"),
    ("take an unreadable token for an unmarked boot", "unreadable token holds a preview",
     'SETUP_PREVIEW && real_setup_boot_unmarked())', 'SETUP_PREVIEW)', "portboot.c"),
    ("let a changing run go without a token", "a run that changes targets needs a token",
     'if (!*id && sys->request && sys->request->mode == SETUP_PREVIEW &&', 'if (!*id &&', "portboot.c"),
    ("allow preview preparation", "preview cannot prepare a token",
     ' || sys->request->mode == SETUP_PREVIEW', '', "portboot.c"),
    ("prepare without the Setup lock", "preparation requires the Setup lock",
     '!sys->lock || ', '', "portboot.c"),
    ("skip APPLY preparation", "APPLY establishes a token",
     'return real_setup_boot_witness(sys, 1) ? PORT_OK : PORT_PENDING;',
     'return real_setup_boot_witness(sys, 0) ? PORT_OK : PORT_PENDING;', "portboot.c"),
    ("ignore a refused serial port", "refused serial port is named and kept",
     "        if (result == PORT_OK && serial_refusal()) {", "        if (0 && serial_refusal()) {"),
    ("accept an incomplete serial answer", "an incomplete serial answer is no refusal",
     "    return read && length == sizeof(reply) &&", "    return read &&"),
    ("omit the RDC service-state check",
     "service state blocks activation while the RDC service is stopped",
     'result = bus ? service_state(manager, rdc, rdc_live) : PORT_OK;', 'result = PORT_OK;'),
    ("omit the platform service-state check",
     "service state blocks stand-down while the platform service runs",
     'service_state(manager, platform, platform_live);', 'PORT_OK;'),
)


def reject_boot_mutations(build):
    side_by_side(build, BOOT_FACT_MUTATIONS, lambda folder, mutation: run_real_facts(folder, mutation=mutation))
    side_by_side(build, BOOT_MUTATIONS, lambda folder, mutation: run_file_fixture(folder, mutation)
                 if mutation[-1] == "portfile.c" else
                 run_restart_fixtures(folder, legacy_only=True, mutation=mutation))


def run_boot_token(build, planner):
    """Run the legacy boot token fixtures and every boot token mutation."""
    if compiler()[1] != "/Fe":
        raise SystemExit("--boot-token requires MSVC 6.0 for the port fixtures.")
    run_file_fixture(build)
    run_real_facts(build)
    run_restart_fixtures(build)
    reject_boot_mutations(build)
    run_lock_fixture(build)
    run_probe_fixture(build)
    apply = HERE.parent / "setupapply.c"
    reading = run(build, planner, apply, fixture_arg="deleted-boot-token")
    print(reading.stdout, end="")
    if reading.returncode:
        return reading.returncode
    original = apply.read_text(encoding="ascii")
    for index, mutation in enumerate(BOOT_APPLY_MUTATIONS):
        directory = build / f"boot-apply-{index}"
        directory.mkdir()
        print(reject_apply_mutation(directory, planner, original, mutation), flush=True)
    return 0


def run_restart_fixtures(build, legacy_only=False, mutation=None):
    labels = (HERE.parent / "strings-draft.txt").read_text(encoding="ascii").splitlines()
    if not {"Keyboard", "Mouse"} <= set(labels):
        raise SystemExit("Missing draft input dialog labels")
    for fixture in (("trestartport",) if legacy_only else ("trestart", "trestartport")):
        cmd, output_flag, _, env = compiler()
        env.update(TEMP=str(build), TMP=str(build), TMPDIR=str(build))
        exe = build / (fixture + ".exe")
        output = [output_flag + str(exe)] if output_flag == "/Fe" else [output_flag, str(exe)]
        libraries = []
        if fixture == "trestartport":
            if output_flag != "/Fe":
                continue
            cmd.remove("/Za")
            libraries = ["/link", "user32.lib", "advapi32.lib"]
        if mutation:
            name, assertion, before, after, *target = mutation
            source = (HERE.parent / (target[0] if target else "portrestart.c")).read_text(
                encoding="ascii")
            if source.count(before) != 1:
                raise SystemExit(f"{name}: expected one restart mutation site")
            changed = build / "restart-mutant.c"
            changed.write_text(source.replace(before, after), encoding="ascii")
            exe = build / "restart-mutant.exe"
            output = [output_flag + str(exe)]
            source_macro = "TEST_BOOT_SOURCE" if target else "TEST_RESTART_SOURCE"
            cmd += [f'/D{source_macro}="{changed.name}"', "/I" + str(build),
                    "/I" + str(HERE.parent)]
        built = invoke(cmd + [str(HERE / (fixture + ".c"))] + output + libraries, build, env)
        require_built(built, mutation[0] if mutation else None)
        reading = invoke([str(exe)], build, env)
        if mutation:
            if reading.returncode != 1 or f"FAIL {assertion}" not in reading.stdout.splitlines():
                raise SystemExit(f"{name}: rejection missing\n{reading.stdout}{reading.stderr}")
            print(f"Rejected {name}")
            continue
        print(reading.stdout, end="")
        if reading.returncode:
            raise SystemExit(reading.stderr or reading.returncode)


FILE_PORT_MUTATIONS = (
    ("accept overlapping descriptor components", 0x42000000,
     "if (at[i] < end[j] && at[j] < end[i])", "if (0 && at[i] < end[j] && at[j] < end[i])",
     "portfile.c"),
)


AGENT_MUTATIONS = (
    ("accept a foreign monitor window as absence", "foreign agent left alone",
     "return result == PORT_NO_CHANGE ? PORT_PENDING : result;",
     "return result == PORT_NO_CHANGE ? PORT_OK : result;"),
    ("no loader path without PSAPI on NT 4.0", "NT 4.0 without PSAPI uses the loader record",
     "if (sys->arch == ARCH_X86)\n", "if (sys->arch == ARCH_X86 && sys->os < OS_NT40)\n"),
    ("never stop a monitor without the kernel's image name", "gentle stop on NT 4.0",
     "if (primary != PORT_DEFERRED &&\n", "if (1 &&\n"),
    ("use the x86 loader path on any architecture",
     "missing PSAPI on unknown architecture stays pending",
     "if (sys->arch == ARCH_X86)\n", "if (1)\n"),
    ("ignore the installed path", "foreign Tool Help agent left alone",
     "if (lstrcmpiA(full, wanted))", "if (0 && lstrcmpiA(full, wanted))"),
    ("accept a loader entry for another image", "loader entry must be the main image",
     "if (image.base == (const BYTE *)peb[2])", "if (image.base)"),
    ("a monitor that started since the plan is a conflict", "a monitor that started since the plan is stopped",
     "    if (result != PORT_OK || (!agent.process && !target))\n        goto done;\n",
     "    if (agent.process && !target && from->presence == STATE_ABSENT)\n        result = PORT_CONFLICT;\n"
     "    if (result != PORT_OK || (!agent.process && !target))\n        goto done;\n"),
    ("hold an absent monitor", "absent agent",
     "if (result != PORT_OK || (!agent.process && !target))",
     "if (result == PORT_OK && !agent.process && !target) result = PORT_PENDING;\n"
     "    if (result != PORT_OK || (!agent.process && !target))"),
    ("skip the graceful request", "gentle agent stop",
     "if (!window || !PostMessageA(window, WM_CLOSE, 0, 0))", "if (!window)"),
    ("shorten the grace time", "forced agent stop after grace",
     "#define AGENT_GRACE_MS (RDCHMON_CLOSE_MS + RDCHMON_RELEASE_MS)",
     "#define AGENT_GRACE_MS RDCHMON_CLOSE_MS"),
    ("skip live readback after exit", "replacement agent still running",
     "result = read_agent(sys, &running);", "result = PORT_OK; running = 0;"),
    ("skip the mapped image binding", "a loader path over another mapped image stays pending",
     "(primary != PORT_OK || mapped_image(agent->process, agent->base, wanted) != PORT_OK))",
     "(primary != PORT_OK))"),
    ("take the primary image from the mapping",
     "a foreign primary image with a mapping of the installed file stays pending",
     "        (primary != PORT_OK || mapped_image(", "        (mapped_image("),
    ("skip the loaded header comparison", "a mapped image with other headers stays pending",
     "    bound = loaded_headers(agent, guard);", "    bound = 1;"),
    ("offer the stop of an unbound monitor", "NT 3.1 observation of other headers stays pending",
     "        if (result == PORT_OK && !bind_agent(&agent, wanted, INVALID_HANDLE_VALUE))\n"
     "            result = PORT_PENDING;\n", ""),
    ("observe without the guarded headers",
     "observation of a mapped image with other headers stays pending",
     "        if (guard == INVALID_HANDLE_VALUE)\n            return 0;\n    }\n    bound = loaded_headers(agent, guard);",
     "        if (guard == INVALID_HANDLE_VALUE)\n            return 0;\n        bound = 1;\n    } else\n        bound = loaded_headers(agent, guard);"),
    ("read the primary image only from the newer reader",
     "the PSAPI primary image name of another file holds the stop",
     "    } else if (file) {", "    } else if (0) {"),
    ("ignore Terminal Server sessions", "another Terminal Server session's mapping holds the stop",
     "return sys->terminal_server ? machine_unmapped(wanted) : PORT_OK;", "return PORT_OK;"),
    ("accept a refused write probe", "another Terminal Server session's mapping holds the stop",
     "ERROR_PATH_NOT_FOUND ? PORT_OK : PORT_PENDING;", "ERROR_PATH_NOT_FOUND ? PORT_OK : PORT_OK;"),
    ("trust a loader record naming another path",
     "a Tool Help record naming another path over the installed image stays pending",
     "if (item == PORT_NO_CHANGE &&", "if (0 &&"),
    ("ignore other sessions", "another session's installed image holds the stop",
     "if (session_image(snapshot, module, flags, entry.th32ProcessID, wanted) !=\n"
     "                PORT_NO_CHANGE && !agent->past_others) {", "if (0) {"),
    ("accept an unqualified process of another session",
     "an unqualified process of another session holds the stop",
     "    if (!process)\n        return PORT_PENDING;\n    modules = snapshot(flags, pid);",
     "    if (!process)\n        return PORT_NO_CHANGE;\n    modules = snapshot(flags, pid);"),
    ("terminate without the release mark", "a window kept after the grace time is held",
     "        GetWindowLongA(window, RDCHMON_MARK_INDEX) != RDCHMON_RELEASED_MARK ||\n", ""),
    ("trust the mark of a window no longer owned",
     "a release mark on a window no longer owned is held",
     "        !owns_window(window, agent->pid))\n        return PORT_DEFERRED;",
     "        0)\n        return PORT_DEFERRED;"),
    ("accept any exit code", "an exit without the release code is held for a restart",
     "&& code == RDCHMON_EXIT_RELEASED ?", "?"),
    ("report an exit with input owed as a stop in progress",
     "an exit with input owed is held for a restart",
     "               PORT_OK : PORT_DEFERRED;", "               PORT_OK : PORT_PENDING;"),
    ("terminate without a window", "a monitor without its window here stays pending",
     "if (!window || !PostMessageA(window, WM_CLOSE, 0, 0))\n        return PORT_PENDING;",
     "if (window)\n        PostMessageA(window, WM_CLOSE, 0, 0);"),
    ("report a timed-out close as nothing posted", "a window kept after the grace time is held",
     "        !owns_window(window, agent->pid))\n        return PORT_DEFERRED;",
     "        !owns_window(window, agent->pid))\n        return PORT_PENDING;"),
    ("open the monitor without the right to end it", "forced agent stop after grace",
     "target ? 0 : PROCESS_TERMINATE", "0"),
    ("end the monitor through another process handle", "forced agent stop after grace",
     "if (!TerminateProcess(agent->process, RDCHMON_EXIT_RELEASED))",
     "if (!TerminateProcess(OpenProcess(PROCESS_TERMINATE, FALSE, agent->pid + 1), 0))"),
)


def run_agent_cleanup(build, restart_already_run=False):
    if compiler()[1] == "/Fe":
        if not restart_already_run:
            run_restart_fixtures(build, legacy_only=True)
        side_by_side(build, AGENT_MUTATIONS, lambda folder, mutation: run_restart_fixtures(
            folder, legacy_only=True, mutation=mutation))
    elif not restart_already_run:
        raise SystemExit("--agent-cleanup requires MSVC 6.0 for the restart port fixture.")
    planner = HERE.parent / "setupplan.c"
    apply = HERE.parent / "setupapply.c"
    reading = run(build, planner, apply, fixture_arg="agent-cleanup")
    print(reading.stdout, end="")
    if reading.returncode:
        raise SystemExit(reading.returncode)
    reading = run(build, planner, apply, fixture_arg="agent-bad-index")
    if reading.returncode:
        raise SystemExit(reading.stdout + reading.stderr)
    for source, fixture, before, after, assertion in (
        (planner, "other_loaded_setup", "int running = setup && p->sys->launched_installed_setup",
         "int running = setup && (setup->flags & ENTRY_LOADED)",
         '!find(OBJ_FILE, "RDCHID\\\\SETUP.EXE", "", 0)'),
        (planner, "upgrade_agent", "stop_monitor(p, e);", "(void)e;",
         "stop && replace && stop->id < replace->id && replace->action == STEP_WRITE"),
        (apply, "undo_with_agent", "(undo && placed_agent(&steps[at])",
         "(undo < 0 && placed_agent(&steps[at])",
         "result.reason == REASON_RECOVERY && result.undone && result.restart == (holds == 2)"),
        (apply, "undo_with_agent", "if (!stopped && !same(&now, &steps[at].intended))", "if (0)",
         "fake.agent.presence == STATE_PRESENT && state(&image) == now.bytes[0]"),
        (apply, "undo_with_agent", "done.restart = done.restart || owed;", ";",
         "result.reason == REASON_RECOVERY && result.undone && result.restart == (holds == 2)"),
        (planner, "leftover_setup",
         "if (leftover)\n            change(p, worker", "if (0 && leftover)\n            change(p, worker",
         "step && step->action == STEP_INVENTORY && !step->owners_after"),
        (apply, "leftover_setup", "done.retained = &s->object;", "(void)s;",
         "result.code == EXIT_DONE && result.retained"),
        (apply, "stop_cancel_bad_index",
         "s->action == STEP_STOP_AGENT && s->after < SETUP_LIMIT &&", "s->action == STEP_STOP_AGENT &&",
         ""),
        (apply, "stop_pending_continues",
         "            goto recover;\n        continuing = 0;\n", "            goto recover;\n",
         "result.code == EXIT_DONE && fake.agent.presence == STATE_ABSENT"),
        (apply, "stop_owed_waits_for_restart",
         "stopped == PORT_DEFERRED ? REBOOT : STOP;", "stopped == PORT_DEFERRED ? WAITING : STOP;",
         "result.code == EXIT_PENDING && result.agent_held == 2"),
        (apply, "stop_owed_waits_for_restart", "            if (stop_held(w, &a, &j)) {\n                j.observed[s->after] = DEFERRED;", "            if (0) {\n                j.observed[s->after] = DEFERRED;",
         "result.code == EXIT_PENDING && result.agent_held == 2 && result.restart"),
        (apply, "stop_owed_waits_for_restart",
         "    return s->action == STEP_STOP_AGENT && j->boot == w->facts.boot &&",
         "    return s->action == STEP_STOP_AGENT &&",
         "result.code == EXIT_DONE && fake.agent.presence == STATE_ABSENT && state(&image) == source[i].live.bytes[0]"),
        (apply, "stop_timeout_then_unconfirmed_exit", "            if (stop_held(w, &a, &j)) {\n                j.observed[s->after] = DEFERRED;", "            if (0) {\n                j.observed[s->after] = DEFERRED;",
         "result.agent_held == 2 && fake.agent_calls == calls"),
        (apply, "stop_replacement_after_close", "            if (stop_held(w, &a, &j)) {\n                j.observed[s->after] = DEFERRED;", "            if (0) {\n                j.observed[s->after] = DEFERRED;",
         "fake.agent_instance == 2 && state(&image) == original"),
        (apply, "stop_interrupted_after_close",
         "j->boot == w->facts.boot &&\n           (j->observed[s->after] == STARTED || j->observed[s->after] == DEFERRED)",
         "j->boot == w->facts.boot &&\n           j->observed[s->after] == DEFERRED",
         "result.code == EXIT_PENDING && result.agent_held == 2 && state(&image) == original"),
        (apply, "stop_unconfirmed_twice",
         "            if (s->action == STEP_STOP_AGENT)\n                j.boot = w->facts.boot;\n", "",
         "fake.agent.presence == STATE_ABSENT && state(&image) == original"),
        (apply, "stop_cancel_after_unconfirmed", "        j.scm_cancel = 1;\n", "",
         "fake.agent_starts == starts + 1"),
        (apply, "stop_cancel_after_unconfirmed",
         "    if (stop_held(w, &a, &j)) {\n        j.observed[a.steps[j.inflight - 1].after] = DEFERRED;",
         "    if (0) {\n        j.observed[a.steps[j.inflight - 1].after] = DEFERRED;",
         "fake.agent_starts == starts && fake.agent.presence == STATE_ABSENT"),
        (apply, "stop_pending_continues",
         "                j.observed[s->after] = UNTOUCHED;\n                if (!intent(p, w, &j))\n                    goto failed;\n",
         "",
         "result.code == EXIT_DONE && fake.agent.presence == STATE_ABSENT && fake.agent_starts == starts"),
        (apply, "stop_pending_continues",
         "        r.agent_held = j->observed[w->saved.steps[j->inflight - 1].after] == DEFERRED ? 2 : 1;",
         "        r.agent_held = 2;", "pending && held.agent_held == 1"),
        (apply, "stop_pending_cancelled",
         "if (continuing && !cancel && j.phase == FORWARD && !j.forward_only &&",
         "if (continuing && j.phase == FORWARD && !j.forward_only &&",
         "fake.agent.presence == STATE_PRESENT && state(&image) == original"),
    ):
        original = source.read_text(encoding="ascii")
        if original.count(before) != 1:
            raise SystemExit("Expected one agent cleanup mutation site: " + fixture)
        changed = build / source.name
        changed.write_text(original.replace(before, after), encoding="ascii")
        reading = run(build, changed if source == planner else planner,
                      changed if source == apply else apply,
                      fixture_arg="agent-cleanup" if assertion else "agent-bad-index")
        # Without an assertion the fixture runs alone, and the fault ends it
        # with an access violation outside the journal.
        caught = reading.returncode in (0xC0000005, -11) if not assertion else (
            reading.returncode == 1 and any(
                line.startswith(f"FAIL fixture {fixture} ") and assertion in line
                for line in reading.stdout.splitlines()))
        if not caught:
            raise SystemExit("Leftover Setup mutation rejection missing\n" + reading.stdout)
        print("Rejected mutation at " + (assertion or fixture))


I2C_FACT_MUTATIONS = (
    ("a PS/2 mouse stands for a PS/2 keyboard on NT 3.1", "NT 3.1 PS/2 keyboard",
     "return !k->read || (!k->stock && !k->rdc);", "return k->read && 0;"),
    ("another subkey accepted", "another subkey",
     "!same_text(item->object.name, \"Services\\\\RDCSMB\\\\Parameters\\\\F03Quiet\"))", "0)"),
    ("F03 mark of another service accepted", "F03 mark of another service",
     "    if (!same_text(key, \"Services\\\\RDCSMB\\\\Parameters\") ||\n"
     "        !same_text(item->object.name, \"Services\\\\RDCSMB\\\\Parameters\\\\F03Quiet\"))",
     "    if (!strstr(item->object.name, \"\\\\Parameters\\\\F03Quiet\"))"),
    ("foreign value in the F03 mark accepted", "foreign value in the F03 mark",
     "same_text(item->object.value, \"Quiet\") &&", "item->object.value[0] &&"),
    ("values of an unknown subkey stop the whole reading again", "another subkey",
     "                    continue;\n            } else\n", "                    break;\n            } else\n"),
    ("own F03 mark stops the walk again", "own F03 mark",
     "            if (own_mark(&item, key))\n                continue;\n", ""),
    ("accept reversed group order", 1, "base && pointer && base < pointer",
     "base && pointer", "portreg.c"),
    ("accept a missing Pointer Port group", 2, "base && pointer && base < pointer",
     "base && (!pointer || base < pointer)", "portreg.c"),
    ("accept duplicate Base groups", 3, "            if (base)\n                return PORT_FAILURE;\n",
     "", "portreg.c"),
    ("accept an embedded empty group", 4, "    if (at != count - 1)\n        return PORT_FAILURE;",
     "    if (at != count - 1)\n        return PORT_OK;", "portreg.c"),
    ("accept an unterminated group list", 5,
     "    if (count < 2 || list[count - 1] || list[count - 2])\n        return PORT_FAILURE;",
     "    if (count < 2 || list[count - 1] || list[count - 2])\n        return PORT_OK;", "portreg.c"),
    ("read a driver's ID list only as far as a snapshot", 8,
     "#define ID_LIST_LIMIT 0x40000UL", "#define ID_LIST_LIMIT 224UL", "portreg.c"),
    ("accept the wrong group list type", 6, "type != REG_MULTI_SZ || size > sizeof(list)",
     "size > sizeof(list)", "portreg.c"),
    ("take a host after the keyboard class for an early one", 8, "own && own < keyboards && own < pointers",
     "own && own < pointers", "portreg.c"),
    ("take a host after the pointer class for an early one", 8, "own && own < keyboards && own < pointers",
     "own && own < keyboards", "portreg.c"),
    ("read a repeated host group at its first entry", 8, "            own = at + 1;",
     "            own = own ? own : at + 1;", "portreg.c"),
    ("compare the host group in its own case", 9, "group[i] >= 'a' && group[i] <= 'z' ? group[i] - ('a' - 'A') : group[i]",
     "group[i]", "portreg.c"),
    ("accept an oversized group list query", 7,
     'if (error != ERROR_SUCCESS)\n        return result(error);\n    if (type != REG_MULTI_SZ || size',
     'if (error != ERROR_SUCCESS)\n        return PORT_OK;\n    if (type != REG_MULTI_SZ || size', "portreg.c"),
    ("require exact security buffer length", 0x78000000,
     "            if (length > capacity)\n                return 0;\n            /* NT 3.1",
     "            if (length != capacity)\n                return 0;\n            /* NT 3.1", "portfile.c"),
    ("refuse the record folder on a zero-length security read", 0x60000000,
     "private_descriptor(data, actual ? actual : n,", "private_descriptor(data, actual,", "portfile.c"),
    ("omit takeover of a running client", "enabled running client",
     "else if (!(absent & (1UL << 4)) && enabled(&start[4])",
     "else if (!(running & (1UL << 4)) && !(absent & (1UL << 4)) && enabled(&start[4])"),
    ("admit an I2C bus with contradictory SCM status", "SCM contradicts bus registration",
     "                       (running & (1UL << 1)) &&\n", ""),
    ("accept an absent client after stand-down", "completed release client absent",
     "(stood_down && s.i2c_client_live.presence != STATE_PRESENT)", "(0)"),
    ("skip revalidation after stand-down", "completed release still running",
     "(!release_pending && (!i2c_activation_ready", "(0 && (!i2c_activation_ready"),
    ("ignore RDCHIDI running during a plathidi Start write", "running RDCHIDI",
     "if (live.presence != STATE_ABSENT &&\n"
     "                (!dword(&live, &service_status) || service_status != SERVICE_STOPPED))",
     "if (live.presence != STATE_ABSENT && !dword(&live, &service_status))"),
    ("ignore RDCHIDI configuration during a plathidi Start write", "enabled RDCHIDI",
     "(!real_decode_service(&live, &config) || config.start != SERVICE_DISABLED)",
     "(!real_decode_service(&live, &config))"),
    ("ignore a missing bus before stand-down", "pending release without bus",
     "((!s.i2c_bus_ready && !state.i2c_bus_planned) ||", "(0 ||"),
    ("ignore independent input after stand-down", "completed release without independent input",
     "(!takeover || (s->independent_input && !(s->os == OS_NT31 && s->stock_ports)))",
     "(1)"),
    ("admit takeover without independent input", "takeover without independent input",
     "p->sys->independent_input && !(p->sys->os == OS_NT31 && p->sys->stock_ports) &&",
     "", "setupplan.c"),
    ("hold a disabled and stopped unowned client", "unrecorded disabled stopped client",
     "    if (s->i2c_bus_ready || s->i2c_bus_offer ||",
     "    if (client && !(client->flags & ENTRY_OWNED) && !(absent & (1UL << 4)))\n"
     "        s->i2c_owner_clear = 0;\n"
     "    if (s->i2c_bus_ready || s->i2c_bus_offer ||"),
    ("accept a host without a system start", "host on demand", "host.start <= 1 && *host.group", "*host.group"),
    ("hold a boot start host", "boot start host", "host.start <= 1 && *host.group",
     "host.start == 1 && *host.group"),
    ("accept a host without a group order answer", "unread group order",
     "r->fact_group_early(p->context, host.group, &early) == PORT_OK &&\n           early",
     "(r->fact_group_early(p->context, host.group, &early), 1)"),
    ("accept a host in a late group", "host in a late group", " == PORT_OK &&\n           early;", " == PORT_OK;"),
    ("ignore another driver's claim on the panel", "host driver lists", "            if (claimed && !s->hosted_claim[k].name[0]) {", "            if (0) {"),
    ("stop at an unreadable device record", "panel after an unreadable record",
     "        if (status == PORT_NO_CHANGE)\n            break;\n        /* A name",
     "        if (status != PORT_OK)\n            break;\n        /* A name"),
    ("compare the bare SERIALCOMM name", "bare SERIALCOMM name",
     "    unsigned at = value[0] == '\\\\' ? 0 : sizeof(prefix) - 1;", "    unsigned at = 0;"),
    ("prefix a full SERIALCOMM name", "full SERIALCOMM name",
     "    unsigned at = value[0] == '\\\\' ? 0 : sizeof(prefix) - 1;", "    unsigned at = sizeof(prefix) - 1;"),
    ("adopt foreign subkeys under the serial service", "foreign subkey under the serial service",
     "            if (k == count)\n                state |= SERIAL_KEY_FOREIGN;",
     "            if (k == count && route)\n                state |= SERIAL_KEY_FOREIGN;"),
    ("adopt foreign values under the serial service", "foreign value under the serial service",
     "            if (k == count)\n                state |= SERIAL_KEY_FOREIGN;",
     "            if (k == count && !route)\n                state |= SERIAL_KEY_FOREIGN;"),
    ("accept a host without its Drivers key", "host without its Drivers key",
     "PORT_OK && value.presence == STATE_PRESENT;", "PORT_OK;"),
    ("end a boot.ini switch only at a blank", "boot.ini switches without a blank",
     " && (!n || line[i] != '/') &&", " &&"),
    ("read only the boot.ini of the Windows drive", "debugger in the boot.ini of C:",
     "        read = boot_file_ports(s, drive[0]);",
     "        read = fold(drive[0]) == fold(root[0]) ? boot_file_ports(s, drive[0]) : 0;"),
    ("read only the boot.ini of C:", "debugger in the boot.ini of the Windows drive",
     "        read = boot_file_ports(s, drive[0]);",
     "        read = drive[0] == 'C' ? boot_file_ports(s, drive[0]) : 0;"),
    ("look only at C: and the Windows drive", "loader file on a third drive",
     "GetDriveTypeA(drive) != DRIVE_FIXED))", "drive[0]))"),
    ("take an unreadable boot.ini for an absent one", "unreadable boot.ini of C:",
     "error == ERROR_NOT_READY ? 0 : -1;", "error == ERROR_NOT_READY ? 0 : 0;"),
    ("let an empty drive answer for the loader", "no disk in C:",
     "missing_path(error) || error == ERROR_NOT_READY", "missing_path(error)"),
    ("read switches in a boot.ini title", "switch words in a title",
     "            if (line[i] == '\"') {", "            if (0) {"),
    ("accept a boot.ini title without its end", "title without its end",
     "                if (!line[i])\n                    ok = 0;", "                ;"),
    ("drop the ports for a row without a COM name", "SERIALCOMM row without a COM name",
     "        if (!com_name((const char *)item.live.bytes))\n            continue;",
     "        if (!com_name((const char *)item.live.bytes)) {\n            ok = 0;\n            break;\n        }"),
    ("stop silently after sixteen controllers", "seventeen controllers",
     "                if (status != PORT_OK || k == 16)\n                    return 0;",
     "                if (k == 16)\n                    break;\n                if (status != PORT_OK)\n                    return 0;"),
    ("stop silently after sixteen buses", "seventeen buses",
     "            if (status != PORT_OK || i == 16)\n                return 0;",
     "            if (i == 16)\n                break;\n            if (status != PORT_OK)\n                return 0;"),
    ("take an unread serial key for an absent one", "unread serial service key",
     "                return state | SERIAL_KEY_UNREAD;\n            state", "                break;\n            state"),
    ("omit I2C activation recheck", "activation recheck",
     "if (!inverse && (!i2c_bus_usable(&facts) ||\n"
     "                             !i2c_activation_ready(&facts, state.i2c_stood_down)))",
     "if (!inverse && !facts.i2c_bus_ready)"),
    ("admit a disabled I2C bus", "disabled bus",
     "value > 1 || service.start", "value > 4 || service.start"),
    ("accept untyped I2C service data", "wrong bus configuration type",
     "    if (!real_decode_service(config, &service) ||",
     "    struct setup_snapshot untyped = *config;\n"
     "    untyped.type = SETUP_SERVICE_DATA;\n"
     "    if (!real_decode_service(&untyped, &service) ||"),
    ("accept I2C bus without Start evidence", "unreadable bus Start",
     "!dword(start, &value) || value > 1 || service.start != value", "(!dword(start, &value) && service.start > 3)"),
    ("accept an absent I2C image", "missing bus image",
     'return image && observe(s, entries, p, OBJ_FILE, image, "") == STATE_PRESENT;\n}\n\nstatic int i2c_client_stood_down',
     'return image && observe(s, entries, p, OBJ_FILE, image, "") != STATE_UNKNOWN;\n}\n\nstatic int i2c_client_stood_down'),
    ("accept an unreadable I2C image", "unreadable bus image",
     'return image && observe(s, entries, p, OBJ_FILE, image, "") == STATE_PRESENT;\n}\n\nstatic int i2c_client_stood_down',
     'return image && observe(s, entries, p, OBJ_FILE, image, "") != STATE_ABSENT;\n}\n\nstatic int i2c_client_stood_down'),
    ("omit I2C image from inventory", "enabled bus and absent client",
     'return image && observe(s, entries, p, OBJ_FILE, image, "") == STATE_PRESENT;\n}\n\nstatic int i2c_client_stood_down',
     'return image && observe(s, entries, p, OBJ_FILE, image, "") == STATE_PRESENT && (--s->entry_count, 1);\n}\n\nstatic int i2c_client_stood_down'),
    ("accept a combined platform service", "combined service present",
     "s->i2c_bus_ready = s->platnt_absent && s->base_before_pointer", "s->i2c_bus_ready = s->base_before_pointer"),
    ("ignore I2C group order", "reversed group order",
     "s->i2c_bus_ready = s->platnt_absent && s->base_before_pointer", "s->i2c_bus_ready = s->platnt_absent"),
    ("accept an unverified I2C client state", "unknown client state",
     "return stopped && real_decode_service", "return (stopped || config->presence) && real_decode_service"),
    ("accept an enabled I2C client", "enabled stopped client",
     "service.start == SERVICE_DISABLED &&\n           dword(start, &value) && value == SERVICE_DISABLED",
     "service.start <= SERVICE_DISABLED &&\n           dword(start, &value) && value <= SERVICE_DISABLED"),
    ("accept a client with unknown configuration", "unknown client configuration",
     "stopped && real_decode_service(config, &service) && service.start == SERVICE_DISABLED &&",
     "stopped && ((real_decode_service(config, &service) && service.start == SERVICE_DISABLED) || config->presence == STATE_UNKNOWN) &&"),
)


I2C_FILE_OWNERSHIP_MUTATION = (
    "discard legacy I2C file ownership", "owned == (exact ? 8U : 2U)",
    "s->owners_after = retirement ? 0 : owners | component;",
    "s->owners_after = retirement || (o.kind == OBJ_FILE && component == CMP_HIDI) ?\n"
    "                      0 : owners | component;",
    "setupplan.c",
)


REAL_FACT_MUTATIONS = {
    "stored-command": (
        "the installed Setup not recognized by its folder", "stored command starts the installed Setup",
        "            same_text(state.launch_dir, r->install_dir)) {",
        "            same_text(state.launch_dir, r->record_dir)) {",
    ),
    "directory": (
        "skipped WinHID record directory enumeration", "closed_enumerations == 2",
        "if (!*owner && !s.record_present) {", "if (!*owner && s.record_present) {",
    ),
    "inf": (
        "omitted INF effect enumeration", "apply.qualify_set(apply.context, &step, 0) == PORT_OK",
        "    else if (kind == OBJ_PACKAGE || kind == OBJ_DEVICE)\n"
        "        list = p->inf.enumerate;\n", "",
    ),
    "inf-guard": (
        "omitted INF effect guard",
        ("apply.guard(apply.context, &step, 0) == PORT_CONFLICT",
         "apply.guard(apply.context, &step, 1) == PORT_CONFLICT"),
        "    if (step->action == STEP_WRITE &&\n"
        "        (step->object.kind == OBJ_PACKAGE || step->object.kind == OBJ_DEVICE))\n"
        "        return qualify_set(ctx, step, inverse);\n", "",
    ),
    "calibration-admission": (
        "leave core locked after admission refusal", 'strcmp(lock_order, "CAc")',
        "if (r->calibration_lock && r->calibration_lock(r, 1) != PORT_OK) {\n        unlock_core(ctx);",
        "if (r->calibration_lock && r->calibration_lock(r, 1) != PORT_OK) {",
    ),
    "calibration-unlock": (
        "release core before admission", 'strcmp(lock_order, "CAac")',
        "        r->calibration_lock(r, 0);\n    unlock_core(ctx);",
        "        unlock_core(ctx);\n    if (r->calibration_lock)\n        r->calibration_lock(r, 0);",
    ),
    "calibration-store": (
        "skip calibration store contention", 'strcmp(lock_order, "CASac")',
        "if (r->calibration_store_lock && r->calibration_store_lock(1) != PORT_OK) {",
        "if (r->calibration_store_lock && r->calibration_store_lock(1) == PORT_OK) {",
    ),
    "shell-list-leaf": (
        "count the shell list as journal content", "shell list is not journal content",
        "if (record_leaf(entry.cFileName))\n            content = 1;",
        "content = 1;",
    ),
    "shell-list-unknown": (
        "refuse a leftover shell list in the census", "core census passes a leftover shell list",
        "!shell_list_leaf(entry.cFileName) &&\n", "\n",
    ),
    "torn-leaf": (
        "refuse what a cut record write leaves", "a cut record write is not journal content",
        " &&\n             !torn_leaf(entry.cFileName)", "",
    ),
    "shell-route-names": (
        "name the facts' shell items by the detected shell", "facts observe the planned shell items",
        "    if (setup_start_menu_items(simple_route(r), r->os, r->shell)) {\n"
        "        group = \"Start Menu\\\\RDC WinHID\";",
        "    if (r->shell == SHELL_START_MENU) {\n"
        "        group = \"Start Menu\\\\RDC WinHID\";",
    ),
    "shell-route-affected": (
        "qualify the shell item set by the detected shell", "kinds & (1U << OBJ_SHELL)",
        "!(setup_start_menu_items(simple_route(r), r->os, r->shell) ?\n"
        "           starts_with(step->object.name, \"Start Menu\\\\\") :",
        "!(r->shell == SHELL_START_MENU ?\n"
        "           starts_with(step->object.name, \"Start Menu\\\\\") :",
    ),
}


SCM_STAGE_ASSERTIONS = (
    "ordinary install: status == PORT_CONFLICT",
    "takeover continuation: status == PORT_CONFLICT",
)


LEGACY_EXACT_MUTATIONS = (
    ("legacy-old-platform-input-admitted", "older platform input blocks exact takeover",
     "if (s->old_platform_input & bit)", "if (0 && (s->old_platform_input & bit))",
     "setupplan.c"),
    ("legacy-reverse-boot-scm-tag",
     "foreign Tag holds recovery after reverse activation boot",
     *LEGACY_RESTART_TAG_EDIT, "portrestart.c"),
    ("legacy-late-takeover-runtime", "exact_cut_hit && timed_forward && timed_handback && !result.restart",
     'step->object.kind == OBJ_START && same_text(step->object.name, "plathidi") &&\n'
     '            (!r->fact_legacy_hidi || r->fact_legacy_hidi(p->context, NULL, 0) != PORT_OK)',
     'step->object.kind == OBJ_START && same_text(step->object.name, "plathidi") && 0',
     "setupfacts.c"),
    ("legacy-late-platform-scm-start", "late_guard_hit && !fake.boot_platform_i2c && !result.restart",
     "read_live(p, &service, &config) == PORT_OK &&\n           read_live(p, &start, &typed)",
     "read_live(p, &service, &config) == PORT_OK && (config.bytes[0] = SERVICE_DISABLED, 1) &&\n"
     "           read_live(p, &start, &typed)",
     "setupfacts.c"),
    ("legacy-late-platform-registry-start", "late_guard_hit && !fake.boot_platform_i2c && result.restart == 0",
     "read_live(p, &start, &typed) == PORT_OK &&",
     "read_live(p, &start, &typed) == PORT_OK && (typed.bytes[0] = SERVICE_DISABLED, 1) &&",
     "setupfacts.c"),
    ("legacy-late-forward-image", "exact_cut_hit && !result.restart",
     "return r->fact_legacy_hidi(p->context, step, inverse);",
     "return inverse ? r->fact_legacy_hidi(p->context, step, inverse) : PORT_OK;", "setupfacts.c"),
    ("legacy-late-inverse-image", "&rdc_file, &value) == PORT_OK && value.presence == STATE_PRESENT",
     "return r->fact_legacy_hidi(p->context, step, inverse);",
     "return inverse ? PORT_OK : r->fact_legacy_hidi(p->context, step, inverse);", "setupfacts.c"),
    ("legacy-untimed-uninstall", "!plan.removed && plan.reason == REASON_UNQUALIFIED",
     "!p->sys->legacy_hidi_timed_takeover) {\n            p->error = REASON_UNQUALIFIED;",
     "0) {\n            p->error = REASON_UNQUALIFIED;", "setupplan.c"),
    ("legacy-late-handback-write", "apply.guard(apply.context, step, 0) == PORT_CONFLICT",
     "(state.hidi_owner_switch && step->ownership && step->object.kind == OBJ_VALUE &&",
     "(0 && step->ownership && step->object.kind == OBJ_VALUE &&", "setupfacts.c"),
    ("legacy-late-handback-continuation", "revalidate(&real, &plan, boundary) == PORT_CONFLICT",
     "if (state.hidi_owner_switch && !s.legacy_hidi_timed_takeover)",
     "if (state.hidi_owner_switch && !s.legacy_hidi_timed_takeover && !s.pending)", "setupfacts.c"),
    ("legacy-removal-with-enabled-platform", "!plan.removed && plan.reason == REASON_STAND_DOWN",
     "!verified && !restore_platform && !p->sys->i2c_client_released",
     "0", "setupplan.c"),
    ("legacy-replacement-root", "same_snapshot(&value, &group)",
     "if (!hidi_root_attributed(p, step, &r->hidi_root_tag))",
     "if (!hidi_root_attributed(p, step, &r->hidi_root_tag) && !inverse)", "setupfacts.c"),
    ("legacy-replacement-root-forward", "apply.guard(apply.context, &plan.steps[i], 0) == PORT_CONFLICT",
     "if (!hidi_root_attributed(p, step, &r->hidi_root_tag))",
     "if (!hidi_root_attributed(p, step, &r->hidi_root_tag) && inverse)", "setupfacts.c"),
    ("legacy-file-held", "plan.selected == CMP_HIDI",
     ": PORT_PENDING;\n        if (status != PORT_OK)\n            return status;\n"
     "        status = r->fact_legacy_hidi(p->context, step, inverse);",
     ": PORT_PENDING;\n        if (status != PORT_OK)\n            return status;\n"
     "        status = PORT_PENDING;", "setupfacts.c"),
    ("legacy-inverse-unchecked", "!plan.selected && (plan.blocked & CMP_HIDI)",
     "/* An admitted image also needs a qualified inverse. */\n"
     "        if (!inverse && r->fact_legacy_hidi(p->context, step, 1) != PORT_OK)",
     "if (!inverse && r->fact_legacy_hidi(p->context, step, 0) != PORT_OK)", "setupfacts.c"),
    ("legacy-collateral-unchecked", "!plan.removed && (plan.blocked & CMP_HIDI)",
     "s->legacy_hidi_runtime_ready && hidi_root_clean(p);",
     "s->legacy_hidi_runtime_ready;", "setupfacts.c"),
    ("legacy-dependency-type", "step->intended.type == SETUP_MULTI_SZ",
     "value.type = i == 5 ? SETUP_MULTI_SZ : SETUP_SZ;",
     "value.type = SETUP_SZ;", "setupplan.c"),
    ("legacy-timed-admission", "!plan.count && plan.reason == REASON_UNQUALIFIED",
     "((s->takeover & CMP_HIDI) && !s->legacy_hidi_timed_takeover)",
     "0", "setupplan.c"),
    ("legacy-timed-handback", "!plan.count && plan.reason == REASON_UNQUALIFIED",
     "r->fact_hidi_timed(p->context, VERIFY_PLATFORM_I2C) == PORT_OK;",
     "1;", "setupfacts.c"),
    ("legacy-inverse-root-collateral", ": residual",
     "(!inverse && !(step->action == STEP_WRITE && step->retirement &&\n"
     "                           step->object.kind == OBJ_KEY) &&\n"
     "             !hidi_root_clean(p)))", "!hidi_root_clean(p))", "setupfacts.c"),
    ("legacy-late-handback-start", "read_live(&ports, &platform_start, &value) == PORT_OK && value.bytes[0] == 4",
     "!hidi_rdc_released(p, &r->hidi_root_tag, inverse))",
     "0 && !hidi_rdc_released(p, &r->hidi_root_tag, inverse))", "setupfacts.c"),
    ("legacy-handback-root-unchecked", "read_live(&ports, &platform_start, &value) == PORT_OK && value.bytes[0] == 4",
     "return tag->type == SETUP_KEY_CREATION && same_snapshot(&key, tag) &&",
     "return tag->type == SETUP_KEY_CREATION &&", "setupfacts.c"),
    ("legacy-takeover-inverse-rejects-absent-registration", "result.restart && read_live(&ports, &platform_start, &value)",
     "if (inverse && typed.presence == STATE_ABSENT &&",
     "if (0 && inverse && typed.presence == STATE_ABSENT &&", "setupfacts.c"),
    ("legacy-activation-image-unchecked", "result.code != EXIT_DONE && !(work.inventory.components & CMP_HIDI)",
     "        return hidi_boot_image(p, w, forward ? b->i2c_verify : b->inverse_i2c_verify,\n"
     "                               forward ? end : first);",
     "        return BOOT_OK;", "setupapply.c"),
    ("legacy-inverse-activation-image-unchecked",
     "setup_inspect(&apply, &work, &resume.displayed).code == EXIT_PENDING",
     "        return hidi_boot_image(p, w, forward ? b->i2c_verify : b->inverse_i2c_verify,\n"
     "                               forward ? end : first);",
     "        return forward ? hidi_boot_image(p, w, b->i2c_verify, end) : BOOT_OK;", "setupapply.c"),
    ("legacy-uncheckpointed-activation-image-unchecked",
     "resume.displayed.sequence && !result.restart",
     "                        checked = hidi_boot_image(p, w, b->inverse_i2c_verify,\n"
     "                                                  b->inverse_after - 1);",
     "                        checked = BOOT_OK;", "setupapply.c"),
    ("legacy-stage-scm-config-unchecked", SCM_STAGE_ASSERTIONS,
     "if (read_live(p, &service, &live) != PORT_OK || live.presence != STATE_ABSENT ||\n"
     "                    p->services.live(p->context, &service, &live) != PORT_OK ||\n"
     "                    live.presence != STATE_ABSENT)",
     "if (p->services.live(p->context, &service, &live) != PORT_OK ||\n"
     "                    live.presence != STATE_ABSENT)", "setupfacts.c"),
    ("legacy-stage-scm-live-unchecked", SCM_STAGE_ASSERTIONS,
     "if (read_live(p, &service, &live) != PORT_OK || live.presence != STATE_ABSENT ||\n"
     "                    p->services.live(p->context, &service, &live) != PORT_OK ||\n"
     "                    live.presence != STATE_ABSENT)",
     "if (read_live(p, &service, &live) != PORT_OK || live.presence != STATE_ABSENT)",
     "setupfacts.c"),
    ("legacy-final-root-collateral", "!resume.displayed.sequence",
     "(!inverse && !(step->action == STEP_WRITE && step->retirement &&\n"
     "                           step->object.kind == OBJ_KEY) &&\n"
     "             !hidi_root_clean(p)))", "(!inverse && !hidi_root_clean(p)))", "setupfacts.c"),
    ("legacy-continuation-root-collateral", "interrupted retention closes the journal",
     "(active & CMP_HIDI) && !s.legacy_hidi_runtime_ready)",
     "(active & CMP_HIDI) && !s.legacy_hidi_ready)", "setupfacts.c"),
    ("legacy-pending-image-collateral", "foreign value blocks a pending image retirement",
     "                           step->object.kind == OBJ_KEY) &&\n"
     "             !hidi_root_clean(p)))",
     "                           (step->object.kind == OBJ_KEY || hidi_image(step))) &&\n"
     "             !hidi_root_clean(p)))", "setupfacts.c"),
    ("legacy-pending-image-registration", "changed registration blocks pending image retirement",
     "!hidi_registration_absent(p, r, 1))", "0 && !hidi_registration_absent(p, r, 1))",
     "setupfacts.c"),
    ("legacy-image-replacement-registration", "changed registration blocks image replacement",
     "if (!activation && !replacement && !placement)", "if (!activation && !placement)", "setupapply.c"),
    ("legacy-placement-root-unchecked",
     ("changed root blocks first placement", "changed root blocks inverse placement"),
     "(step->expected.presence == STATE_PRESENT || step->action == STEP_WRITE)) {",
     "step->expected.presence == STATE_PRESENT) {", "setupfacts.c"),
    ("legacy-placement-registration-unchecked",
     ("changed registration blocks first placement", "changed registration blocks inverse placement"),
     "if (!activation && !replacement && !placement)",
     "if (!activation && !replacement)", "setupapply.c"),
    ("legacy-same-boot-inverse-evidence-unchecked",
     ("same-boot image change blocks reverse restart",
      "same-boot ImagePath change blocks reverse restart"),
     "if (boundary && effect == NOT_WRITTEN && !hidi_activation_ready(p, w, s, 1))",
     "if (0 && boundary && effect == NOT_WRITTEN && !hidi_activation_ready(p, w, s, 1))",
     "setupapply.c"),
    ("legacy-inverse-activation-root-unchecked",
     ("foreign Tag blocks inverse activation",
      "foreign Tag blocks checkpointed reverse restart"),
     "            if (inverse && !hidi_root_clean(p))\n                return PORT_CONFLICT;\n",
     "", "setupfacts.c"),
    ("legacy-exact-activation-recheck-omitted", "unready bus blocks forward activation",
     "                return status;\n            if (!i2c_bus_usable(&facts) || !i2c_activation_ready(&facts, state.i2c_stood_down))\n"
     "                return PORT_CONFLICT;\n        }\n        if (step->object.kind == OBJ_VALUE",
     "                return status;\n            if (0)\n"
     "                return PORT_CONFLICT;\n        }\n        if (step->object.kind == OBJ_VALUE",
     "setupfacts.c"),
    ("legacy-checkpointed-activation-unchecked",
     ("changed image blocks checkpointed reverse restart",
      "changed ImagePath blocks checkpointed reverse restart",
      "changed image blocks checkpointed forward restart",
      "changed ImagePath blocks checkpointed forward restart",
      "foreign Tag blocks checkpointed reverse restart"),
     "trigger_state(p, w, &j, 0) != GOOD ||\n                !hidi_restart_ready(p, w, &j))",
     "trigger_state(p, w, &j, 0) != GOOD ||\n                (0 && !hidi_restart_ready(p, w, &j)))",
     "setupapply.c"),
    ("legacy-first-forward-activation-unchecked", "changed ImagePath blocks first forward restart",
     "WAIT_FORWARD, s->id, mode) != GOOD ||\n                    !hidi_restart_ready(p, w, &j))",
     "WAIT_FORWARD, s->id, mode) != GOOD)", "setupapply.c"),
    ("legacy-first-reverse-activation-unchecked", "changed ImagePath blocks first reverse restart",
     "WAIT_REVERSE, boundary, mode) != GOOD ||\n                !hidi_restart_ready(p, w, &j))",
     "WAIT_REVERSE, boundary, mode) != GOOD)", "setupapply.c"),
    ("legacy-forward-activation-evidence", "changed staging blocks forward activation",
     "if (!hidi_mutation_ready(p, w, s, 0))", "if (0 && !hidi_mutation_ready(p, w, s, 0))",
     "setupapply.c"),
    ("legacy-inverse-activation-evidence", "changed image blocks inverse activation",
     "if (qualified != PORT_OK || !hidi_mutation_ready(p, w, s, 1))",
     "if (qualified != PORT_OK || (0 && !hidi_mutation_ready(p, w, s, 1)))",
     "setupapply.c"),
    ("legacy-retained-root-rejected", "plan.selected == CMP_HIDI && plan.restart",
     "                same_snapshot(&live, &tag)) {",
     "                0 && same_snapshot(&live, &tag)) {", "setupfacts.c"),
    ("legacy-replacement-root-admitted", "!(plan.selected & CMP_HIDI)",
     "                same_snapshot(&live, &tag)) {",
     "                live.type == SETUP_KEY_CREATION) {", "setupfacts.c"),
    ("legacy-unrelated-file", "an unrelated file takes the common file effects",
     "int legacy_image = r->legacy_hidi_exact && hidi_image(step);",
     "int legacy_image = r->legacy_hidi_exact && kind == OBJ_FILE;", "setupfacts.c"),
    ("legacy-image-without-file-route", "legacy image without the file route is refused",
     "        (!(kind == OBJ_SHELL && step->component == CMP_COMMON &&",
     "        (!(r->legacy_hidi_exact && hidi_image(step)) &&\n"
     "         !(kind == OBJ_SHELL && step->component == CMP_COMMON &&", "setupfacts.c"),
    ("legacy-image-skips-file-effects", ("read-only legacy image held before planning",
                                         "legacy image without the file route facts holds"),
     "status = r->fact_file_effects ? r->fact_file_effects(p->context, step) : PORT_PENDING;",
     "status = PORT_OK;", "setupfacts.c"),
    ("legacy-late-rdc-registration", "!exact_runtime_held && !result.restart",
     "!hidi_registration_absent(p, r, 0))", "0 && !hidi_registration_absent(p, r, 0))", "setupfacts.c"),
    ("legacy-upgrade-without-release", "plan.selected == CMP_HIDI && plan.restart",
     "        release_hidi_for_upgrade(p);", "        if (0) release_hidi_for_upgrade(p);",
     "setupplan.c"),
    ("legacy-upgrade-inverse-verifies-running-owner", "result.restart && read_live(&ports, &start, &value)",
     "                     VERIFY_RDC_I2C, VERIFY_RELEASED_I2C);",
     "                     VERIFY_RDC_I2C, VERIFY_RDC_I2C);",
     "setupplan.c"),
    ("legacy-stage-order", "stand_down && stand_down < staged_start && staged_start < image_step",
     "        if (staged)\n            hidi_start(p, 4, 0);\n        if (p->error != REASON_NONE)\n"
     "            return;\n        payload(p, d->file, d->bit);",
     "        payload(p, d->file, d->bit);\n        if (staged)\n            hidi_start(p, 4, 0);",
     "setupplan.c"),
)


def run_real_facts(build, focused=False, mutation=None, takeover=False):
    variant = mutation if isinstance(mutation, str) else None
    if isinstance(mutation, tuple) and mutation[-1] in ("portreg.c", "portfile.c"):
        fixture = build / "file-fixture-mutant" / Path(mutation[-1]).stem
        fixture.mkdir(parents=True, exist_ok=True)
        return run_file_fixture(fixture, mutation)
    cmd, output_flag, include_flag, env = compiler()
    if output_flag != "/Fe":
        if focused:
            raise SystemExit("The facts fixtures require the MSVC kit and Windows headers.")
        return
    import hashlib

    fixture = build / ("i2c-facts" if focused else "real-facts")
    if variant:
        mutation = REAL_FACT_MUTATIONS[variant]
        fixture = fixture.with_name(f"{fixture.name}-{variant}")
    elif mutation:
        fixture = fixture.with_name(f"{fixture.name}-mutant")
    fixture.mkdir(exist_ok=bool(mutation))
    flags = []
    planner = HERE.parent / "setupplan.c"
    entry_port = HERE.parent / "setupreal.c"
    apply_core = HERE.parent / "setupapply.c"
    if mutation:
        name, assertion, before, after, *target = mutation
        source_path = HERE.parent / (target[0] if target else "setupfacts.c")
        source = source_path.read_text(encoding="ascii")
        if source.count(before) != 1:
            raise SystemExit(f"{name}: expected one mutation site in {source_path.name}")
        if source_path == planner:
            planner = fixture / "plan-mutant.c"
            changed = planner
        elif source_path == entry_port:
            entry_port = fixture / entry_port.name
            changed = entry_port
        elif source_path == apply_core:
            apply_core = fixture / apply_core.name
            changed = apply_core
        elif source_path.name == "portscm.c":
            changed = fixture / "scm-mutant.c"
            flags = ['/DTEST_SCM_SOURCE="scm-mutant.c"', include_flag + str(fixture)]
        elif source_path.name == "portrestart.c":
            changed = fixture / "restart-mutant.c"
            flags = ['/DTEST_RESTART_SOURCE="restart-mutant.c"', include_flag + str(fixture)]
        else:
            changed = fixture / "facts-mutant.c"
            flags = ['/DTEST_FACTS_SOURCE="facts-mutant.c"', include_flag + str(fixture)]
        changed.write_text(source.replace(before, after), encoding="ascii")
        apply_core = quicker_apply(fixture, apply_core)
    env.update(TEMP=str(fixture), TMP=str(fixture), TMPDIR=str(fixture))
    sources = [HERE / "trealapply.c", HERE / "trecordscm.c", HERE / "fakesys.c", HERE / "trestartport.c",
               entry_port, planner, apply_core, HERE.parent / "setupargs.c"]
    binary = fixture / "trealapply.exe"
    compiled = invoke(
        [flag for flag in cmd if flag != "/Za"] +
        [include_flag + str(HERE.parent), "/Fe" + str(binary), "/DTEST_RESTART_APPLY"] + flags +
        [str(source) for source in sources] + ["/link", "advapi32.lib", "kernel32.lib", "user32.lib"],
        fixture, env)
    require_built(compiled, mutation[0] if mutation else None)
    if focused:
        reading = invoke([str(binary), "facts"], fixture, env)
        if mutation:
            required = (assertion,) if isinstance(assertion, str) else assertion
            lines = reading.stdout.splitlines()
            missing = [label for label in required
                       if not any(line.startswith(f"FAIL {label}:") for line in lines)]
            if reading.returncode != 1 or missing:
                raise SystemExit(f"{name}: missing failure for {', '.join(missing) or required[0]}\n"
                                 + reading.stdout + reading.stderr)
            print(f"Rejected {name} in {', '.join(required)}", flush=True)
        else:
            print(reading.stdout, end="")
            if reading.returncode:
                raise SystemExit(reading.stderr or reading.returncode)
        return 0
    media = []
    for tree in ("install", "upgrade"):
        root = fixture / tree
        manifest = []
        for entry in (
            "nt3-4/SETUP.EXE", "nt3-4/RDCHMON.EXE", "readme.txt", "SETTINGS.TXT",
            "nt3-4/RDCHCFN.EXE", "tools/RDCHCF32.EXE", "nt3-4/RDCHID.CPL", "nt3-4/RDCPS2.SYS",
            "nt3-4/RDCSMB.SYS", "nt3-4/RDCHIDI.SYS", "nt3-4/PLATI2C.SYS",
        ):
            path = root / entry
            path.parent.mkdir(parents=True, exist_ok=True)
            versioned = entry in ("readme.txt", "nt3-4/RDCPS2.SYS") or (
                takeover in ("legacy-exact", "last-known-good", "shell-items") and entry == "nt3-4/RDCHIDI.SYS"
            ) or (takeover == "recorded" and entry == "nt3-4/PLATI2C.SYS")
            payload = (entry + (tree if versioned else "")).encode("ascii")
            path.write_bytes(payload)
            manifest.append(hashlib.sha256(payload).hexdigest() + "  " + entry + "\r\n")
        if takeover == "recorded":
            # A driver file that does not match its row; RDCTOUCH.SYS has none.
            (root / "nt3-4/RDCTSER.SYS").write_bytes(b"damaged")
            manifest.append(hashlib.sha256(b"whole").hexdigest() + "  nt3-4/RDCTSER.SYS\r\n")
        (root / "SHA256.TXT").write_bytes("".join(manifest).encode("ascii"))
        media.append(str(root / "nt3-4"))
    if takeover == "recorded":
        arguments = [takeover] + media
    elif takeover in ("legacy-exact", "last-known-good", "shell-items"):
        arguments = [takeover] + media
    else:
        arguments = ["takeover", media[0]] if takeover else media
    reading = invoke([str(binary)] + arguments, fixture, env)
    if mutation:
        expected = (assertion,) if isinstance(assertion, str) else assertion
        failures = [line for line in reading.stdout.splitlines() if line.startswith("FAIL line ")]
        missing = [check for check in expected if not any(check in line for line in failures)]
        if reading.returncode != 1:
            raise SystemExit(f"{name}: expected exit 1, got {reading.returncode}\n"
                             + reading.stdout + reading.stderr)
        if missing:
            raise SystemExit(f"{name}: missing failure for {', '.join(missing)}\n"
                             + reading.stdout + reading.stderr)
        print(f"Rejected {name}")
        return
    print(reading.stdout, end="")
    if reading.returncode:
        raise SystemExit(reading.stderr or reading.returncode)
    if takeover in ("legacy-exact", "last-known-good", "shell-items", "recorded"):
        return 0
    takeover = invoke([str(binary), "takeover", media[0]], fixture, env)
    print(takeover.stdout, end="")
    if takeover.returncode:
        raise SystemExit(takeover.stderr or takeover.returncode)


if __name__ == "__main__":
    raise SystemExit(main())
