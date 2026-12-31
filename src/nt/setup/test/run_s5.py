# SPDX-License-Identifier: GPL-2.0-or-later
"""Build and run the S5 nt-x86 INF host fixtures and their mutants with python -I.

A fixture is a test/t*.c file whose first lines carry
    /* s5-link: <sources relative to src/nt/setup> */
    /* s5-tests: <test names> */
and, for the tests that are sweeps of cuts and take "K/N" as a second argument,
    /* s5-sweeps: <test names> */
Run without arguments it runs every test, prints "<name> ok" for each
passing test and "<name> FAIL <line>" for each failed check, and exits
nonzero on any failure; run with one test name it runs only that test.

A mutation module is a test/*_s5_mutations.py file defining MUTATIONS, a
sequence of (file, old, new, test) tuples: file is relative to
src/nt/setup and holds old exactly once, and the named test must fail
when old is replaced by new. Each mutant is built in its own copy of
src/nt/setup, which is deleted after it is judged.
"""
import argparse
from concurrent.futures import ThreadPoolExecutor
import os
from pathlib import Path
import re
import runpy
import shutil
import subprocess
from tempfile import TemporaryDirectory

HERE = Path(__file__).resolve().parent
SETUP = HERE.parent
MARKER_LINES = 8
LINK = re.compile(r"/\*\s*s5-link:\s*(.*?)\s*\*/")
TESTS = re.compile(r"/\*\s*s5-tests:\s*(.*?)\s*\*/")
SWEEPS = re.compile(r"/\*\s*s5-sweeps:\s*(.*?)\s*\*/")
SWEEP_PARTS = 8
NAME = re.compile(r"[A-Za-z_][A-Za-z_0-9]*\Z")
# Generous, since builds share the machine and the longest power-cut sweep
# takes minutes; a hang still ends.
# The longest cut rows take half an hour each where builds share the machine.
INVOKE_TIMEOUT = 3600
WORKERS = max(1, int(os.environ.get("RDCH_JOBS") or 4))


def compiler():
    """run.py's MSVC 6 host compile, without /Za: the S5 modules and the
    fake include windows.h, as the native INF adapter fixture does."""
    configured = os.environ.get("MSVC6DIR")
    kit = Path(configured) if configured else SETUP.parents[2] / "tools" / "msvc600"
    vc = kit / "VC98"
    cl = vc / "Bin" / "CL.EXE"
    if not cl.is_file():
        raise SystemExit("Set MSVC6DIR to the installed kit: the S5 fixtures need MSVC 6.")
    env = dict(os.environ)
    directories = [str(cl.parent), str(kit / "Common" / "MSDev98" / "Bin")]
    env["PATH"] = os.pathsep.join(directories + [env["PATH"]])
    env["INCLUDE"] = str(vc / "Include")
    env["LIB"] = str(vc / "Lib")
    for option in ("CL", "_CL_", "LINK", "_LINK_"):
        env.pop(option, None)
    return [str(cl), "/nologo", "/TC", "/W3", "/WX", "/MT", "/O2"], env


def invoke(args, cwd, env):
    flags = subprocess.CREATE_NO_WINDOW if os.name == "nt" else 0
    return subprocess.run(args, cwd=cwd, env=env, capture_output=True, text=True,
                          timeout=INVOKE_TIMEOUT, creationflags=flags)


def markers(path):
    with path.open(encoding="ascii") as text:
        head = "".join(text.readline() for _ in range(MARKER_LINES))
    link, tests = LINK.search(head), TESTS.search(head)
    if not link and not tests:
        return None
    if not link or not tests:
        raise SystemExit(f"{path.name}: s5-link and s5-tests markers go together")
    sources = link.group(1).split()
    names = tests.group(1).split()
    if not names or len(set(names)) != len(names) or not all(NAME.match(n) for n in names):
        raise SystemExit(f"{path.name}: s5-tests needs unique C identifiers")
    for source in sources:
        relative = Path(source)
        if relative.is_absolute() or ".." in relative.parts or not (SETUP / relative).is_file():
            raise SystemExit(f"{path.name}: s5-link source {source} is not a file under src/nt/setup")
    sweeps = SWEEPS.search(head)
    sweeps = sweeps.group(1).split() if sweeps else []
    if not set(sweeps) <= set(names):
        raise SystemExit(f"{path.name}: s5-sweeps names an unknown test")
    return {"fixture": path, "sources": sources, "tests": names, "sweeps": sweeps}


def discover():
    fixtures = [found for found in (markers(path) for path in sorted(HERE.glob("t*.c"))) if found]
    names = [name for fixture in fixtures for name in fixture["tests"]]
    duplicates = sorted({name for name in names if names.count(name) > 1})
    if duplicates:
        raise SystemExit("S5 test names used by more than one fixture: " + ", ".join(duplicates))
    return fixtures


def build(fixture, tree, folder):
    """Compile the fixture and its sources from tree (src/nt/setup or a
    mutant copy of it) into folder; return the executable path."""
    cmd, env = compiler()
    env.update(TEMP=str(folder), TMP=str(folder), TMPDIR=str(folder))
    # The files a test writes need not reach the disk: no test can take the
    # power away. The calls the fixtures count go through their fakes.
    no_flush = folder / "noflush.c"
    no_flush.write_text("int __stdcall s5_no_flush(void *file) { return file != (void *)-1; }\n", encoding="ascii")
    cmd.append("/DFlushFileBuffers=s5_no_flush")
    exe = folder / (fixture["fixture"].stem + ".exe")
    sources = [str(tree / "test" / fixture["fixture"].name)]
    sources += [str(tree / source) for source in fixture["sources"]] + [str(no_flush)]
    built = invoke(cmd + ["/I" + str(tree), "/I" + str(tree / "test")] + sources +
                   ["/Fe" + str(exe)], folder, env)
    if built.returncode:
        raise SystemExit(f"{fixture['fixture'].name}: build failed\n{built.stdout}{built.stderr}")
    return exe, env


def judge(fixture, reading, names):
    lines = reading.stdout.splitlines()
    failed = [line for line in lines if " FAIL " in line]
    missing = [name for name in names if f"{name} ok" not in lines]
    if reading.returncode or failed or missing:
        raise SystemExit(f"{fixture['fixture'].name}: exit {reading.returncode}, "
                         f"not passed: {' '.join(missing) or '-'}\n{reading.stdout}{reading.stderr}")


def start_fixture(fixture, folder, workers, only=None):
    """Build the fixture and start its tests; returns what finish_fixture waits for."""
    folder.mkdir()
    exe, env = build(fixture, SETUP, folder)
    names = [only] if only else fixture["tests"]
    started = {name: [] for name in names}

    # One run for each test, in its own folder: the time limit is for one
    # run, and the engine's tests together take longer than it.
    def one(index, arguments):
        own = folder / f"t{index}"
        own.mkdir()
        return invoke([str(exe), *arguments], own, dict(env, TEMP=str(own), TMP=str(own), TMPDIR=str(own)))

    # The sweeps are the longest, so they start first.
    runs = [(name, [name, f"{part}/{SWEEP_PARTS}"]) for name in names if name in fixture["sweeps"]
            for part in range(SWEEP_PARTS)]
    runs += [(name, [name]) for name in names if name not in fixture["sweeps"]]
    for index, (name, arguments) in enumerate(runs):
        started[name].append(workers.submit(one, index, arguments))
    return started


def finish_fixture(fixture, started):
    for name, runs in started.items():
        for run in runs:
            reading = run.result()
            judge(fixture, reading, [name])
        print(reading.stdout, end="", flush=True)
    return len(started)


def mutation_modules():
    found = []
    for path in sorted(HERE.glob("*_s5_mutations.py")):
        mutations = runpy.run_path(str(path)).get("MUTATIONS")
        if mutations is None:
            raise SystemExit(f"{path.name}: no MUTATIONS")
        for entry in mutations:
            if len(entry) != 4 or not all(isinstance(part, str) for part in entry):
                raise SystemExit(f"{path.name}: each mutation is (file, old, new, test)")
            found.append((path.name,) + tuple(entry))
    return found


def copy_tree(target):
    """A copy of src/nt/setup with only its sources, so that a mutated
    header is the one every including file sees."""
    def ignore(directory, names):
        return [name for name in names if not (Path(directory, name).is_dir() or
                Path(name).suffix.lower() in (".c", ".h", ".rc", ".manifest", ".txt"))]
    shutil.copytree(SETUP, target, ignore=ignore)


def reject_mutant(index, module, file, old, new, test, fixtures, build_dir):
    owner = next((fixture for fixture in fixtures if test in fixture["tests"]), None)
    if owner is None:
        raise SystemExit(f"{module}: mutation {index} names unknown test {test}")
    linked = {Path(source).as_posix() for source in owner["sources"]}
    linked.add("test/" + owner["fixture"].name)
    # A source the fixture takes in as text.
    linked.update(re.findall(r'^#include "\.\./(\w+\.c)"', owner["fixture"].read_text(encoding="ascii"), re.M))
    target_file = Path(file).as_posix()
    if not target_file.endswith(".h") and target_file not in linked:
        raise SystemExit(f"{module}: {file} is not linked into the fixture of {test}")
    folder = build_dir / f"s5-mutant-{index}"
    folder.mkdir()
    try:
        # As in src: infsetup.c names ../../include.
        tree = folder / "nt" / "setup"
        copy_tree(tree)
        (folder / "include").mkdir()
        for header in ("rdchver.h", "rdchset.h", "untried-ids.h", "apple-id.h"):
            shutil.copyfile(SETUP.parents[1] / "include" / header, folder / "include" / header)
        (folder / "win32" / "setupwiz").mkdir(parents=True)
        for header in ("wizdata.h", "wizwin.h"):
            shutil.copyfile(SETUP.parents[1] / "win32/setupwiz" / header, folder / "win32/setupwiz" / header)
        path = tree / file
        original = path.read_bytes().decode("ascii")
        old_text, new_text = old, new
        if "\r\n" in original:
            old_text, new_text = old.replace("\n", "\r\n"), new.replace("\n", "\r\n")
        if original.count(old_text) != 1:
            raise SystemExit(f"{module}: mutation {index} site in {file} is not unique")
        path.write_bytes(original.replace(old_text, new_text).encode("ascii"))
        out = folder / "out"
        out.mkdir()
        exe, env = build(owner, tree, out)
        reading = invoke([str(exe), test], out, env)
        if reading.returncode == 0 or f"{test} FAIL " not in reading.stdout:
            raise SystemExit(f"{module}: mutant {index} ({file}) not rejected by {test}\n"
                             f"{reading.stdout}{reading.stderr}")
        return f"Rejected {module} mutant {index} with {test}"
    finally:
        shutil.rmtree(folder, ignore_errors=True)


def check_pad_names():
    """padnames.h has the driver's own list of pads."""
    names = re.findall(r'"([^"]+)"', (SETUP / "padnames.h").read_text(encoding="ascii"))
    source = (SETUP.parents[1] / "core" / "smbus" / "nt" / "smbtpdec.c").read_text(encoding="ascii")
    listed = re.search(r"IntertouchIds\[\] = \{(.*?)NULL", source, re.S)
    if not listed or not names or names != re.findall(r'"([^"]+)"', listed.group(1)):
        raise SystemExit("padnames.h: not the pads of smbtpdec.c")


def check_touch_models():
    """The engine fixture names the systems as the shipped RDCTOUCH.INF does."""
    shipped = (SETUP.parents[1] / "wdm" / "rdctouch.inf").read_text(encoding="ascii")
    line = re.search(r"%Provider% = (RDC, .*)", shipped)
    fixture = (SETUP / "test" / "tinf_engine.c").read_text(encoding="ascii")
    if not line or "%P%=" + line.group(1).strip() + "\\r" not in fixture:
        raise SystemExit("tinf_engine.c: not the systems of RDCTOUCH.INF")


def check_roles_selected():
    """A role that no other driver makes a device for is one Setup looks for
    itself: select_devices names it."""
    code = (SETUP / "infsetup.c").read_text(encoding="latin-1")
    table = re.search(r"x86_packages\[X86_ROLE_COUNT\] = \{(.*?)\n\};", code, re.S).group(1)
    body = re.search(r"\nstatic void select_devices\(.*?\n\}", code, re.S).group(0)
    for entry in re.split(r"\},\s*\{", table):
        role = re.search(r"\b(X86_[A-Z0-9]+)\b", entry).group(1)
        if re.search(r"NULL,\s*X86_ROLE_COUNT", entry) and role not in body:
            raise SystemExit(f"infsetup.c: select_devices never looks for {role}")


def run_s5(build_dir, only=None):
    """Run every S5 fixture and mutant under build_dir (an existing
    directory); with only, the fixture test and the mutants of that test."""
    build_dir = Path(build_dir)
    check_pad_names()
    check_touch_models()
    check_roles_selected()
    fixtures = discover()
    if only and not any(only in fixture["tests"] for fixture in fixtures):
        raise SystemExit(f"no S5 test named {only}")
    passed = 0
    mutations = [entry for entry in mutation_modules() if not only or entry[4] == only]
    with ThreadPoolExecutor(max_workers=WORKERS) as workers:
        try:
            started = [(fixture, start_fixture(fixture, build_dir / f"s5-fixture-{index}", workers, only))
                       for index, fixture in enumerate(fixtures) if not only or only in fixture["tests"]]
            jobs = [workers.submit(reject_mutant, index, *entry, fixtures, build_dir)
                    for index, entry in enumerate(mutations)]
            for fixture, runs in started:
                passed += finish_fixture(fixture, runs)
        except BaseException:
            workers.shutdown(wait=False, cancel_futures=True)
            raise
        survivors = []
        for job in jobs:
            try:
                print(job.result(), flush=True)
            except SystemExit as failure:
                survivors.append(str(failure))
    if survivors:
        raise SystemExit("\n".join(survivors))
    print(f"{passed} S5 tests passed, {len(mutations)} S5 mutations rejected", flush=True)


def main():
    parser = argparse.ArgumentParser(description=__doc__,
                                     formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--build-dir", type=Path, help="parent directory for temporary builds")
    parser.add_argument("--only", metavar="NAME", help="run one S5 test and its mutants")
    args = parser.parse_args()
    directory = None
    if args.build_dir is not None:
        directory = Path(os.path.abspath(args.build_dir))
        if directory.resolve() != directory or not directory.is_dir():
            raise SystemExit("The requested build directory must exist without redirection.")
    with TemporaryDirectory(prefix="nt-setup-s5-", dir=directory) as work:
        run_s5(Path(work), args.only)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
