# SPDX-License-Identifier: GPL-2.0-or-later
"""Run the builds and the host tests a change must pass, side by side.

    python scripts/gate.py [--jobs N] [NAME...]     what changed since it passed
    python scripts/gate.py --release                everything, nothing reused

Each step runs in a tree of its own that holds only the files the step
declares (STEPS below), so a step cannot read a file it does not name. With
--release or --inputs the tree holds every file, so that no list can hide one
from a check, and a step seen reading a file it does not declare fails. (On
Windows a file that shutil.copy2 or copytree copies is not seen.) A step
that passed before is not run again when the hashes of all of these are the
same: the files of its tree, the platform checkout's files, the kits, the
tools of WSL, Python, the step's own commands and this script. The line then
says "unchanged", never "passed". A pass in a tree that holds more than the
declared files is not kept for that. --force runs every step again; --release
does too, refuses a tree with changes that are not committed, and counts a
step that could not run on this PC as owed.

The kits come from the environment as the build scripts take them: WATCOM,
NASM, MSVC6DIR, NTDDKDIR, WINDDK71DIR, WIN98DDK and WIN95DDK, and
WATCOM_LINUX for the WSL steps (the Linux Open Watcom, a path of WSL). On a
PC without WSL or without WATCOM_LINUX those steps are not run and stay owed:
run them by name on another PC.
PLATFORMDIR or --platform-dir is a clean checkout of rdc-platform-drivers at
the commit in src/platform.commit.

Exit 0: every step asked for passed or is unchanged. 1: a step failed.
3: none failed, and at least one was not run here and is still owed.
"""
import argparse
from collections import Counter
from concurrent.futures import ThreadPoolExecutor
import ctypes
import hashlib
import importlib.metadata
import importlib.util
import json
import msvcrt
import os
from pathlib import Path
import re
import shutil
import subprocess
import sys
import tarfile
import threading
import time

ROOT = Path(__file__).resolve().parents[1]
KITS = ("WATCOM", "NASM", "MSVC6DIR", "NTDDKDIR", "WINDDK71DIR", "WIN98DDK", "WIN95DDK")
NOT_RUN = 3  # a command's exit for "Windows refuses this here", as timports.py --junctions
SETTINGS_PIN = "9c85322"  # the platform export src/nt/test/settings-golden was recorded against
ALL = (".",)


def py(*args):
    return [sys.executable, "-B", *args]


def cmd(*args):
    return ["cmd.exe", "/d", "/c", *args]


def sh(*args):
    return ["sh", *args]


class At:
    """A command that runs in a folder of the tree, or for a "mnt" step on Windows' side."""

    def __init__(self, argv, folder=".", windows=False):
        self.argv, self.folder, self.windows = argv, folder, windows


class Step:
    """name; commands, run one after another in one tree; seconds, a guess
    that only sets the order; inputs, the files and folders of the repository
    its tree holds, "-" before one that is left out. jobs: how many processes the step runs at once at most
    (RDCH_JOBS tells it how many it may). where: "win", "wsl" (WSL, on its own
    disk) or "mnt" (WSL over the Windows tree, for a step that also starts
    Windows programs). history: the tree is a clone, and the result belongs to
    the commit. platform: the step builds in a platform checkout of its own.
    may_skip: the tests, by name, that may be left out without making the step
    owed, each as often as it is given; the gate prints them. early: no other
    step begins before every early one has ended, and its failure stops the
    steps not begun, --keep-going or not."""

    def __init__(self, name, seconds, commands, inputs=ALL, jobs=1, where="win", history=False,
                 platform=False, env=None, early=False, limit=7200, may_skip=()):
        self.name, self.seconds, self.inputs, self.jobs = name, seconds, inputs, jobs
        self.commands = [c if isinstance(c, At) else At(c) for c in commands]
        self.where, self.history, self.platform, self.env = where, history, platform, env or {}
        self.early, self.limit, self.may_skip = early, limit, may_skip

    def described(self):
        return [self.name, self.where, self.history, self.platform, sorted(self.env.items()), self.limit,
                [(c.argv, c.folder, c.windows) for c in self.commands], list(self.inputs)]


def nt(part, seconds, **more):
    return Step("nt-" + part, seconds, [py("src/nt/setup/test/run.py", "--part", part)], **more)


def wsl(name, seconds, *command, **more):
    return Step(name, seconds, [list(command)], where=more.pop("where", "wsl"), **more)


def guest_tests():
    """The judges and helpers of the guest readings. -v names each test, so that one left out has a name."""
    return [At(py(path.name, *(["-v"] if "unittest.main(" in path.read_text(encoding="utf-8") else [])),
               path.parent.relative_to(ROOT).as_posix())
            for path in sorted((ROOT / "tests/guests").glob("*/test_*.py"))]


PS2 = "src/core/ps2/test/"
# Inputs. A step that searches a folder for files takes that folder whole, and
# one that may look anywhere keeps ALL.
SHARED = ("src/core", "src/dos", "src/include", "src/platform.commit")
NT = ("src/nt", "-src/nt/setup")
VXD = ("src/vxd", "-src/vxd/installer")
SETUP_WINDOW = ("src/win32/setupwiz", "src/win32/ui")
NT_SETUP = ("scripts", "src/core", "src/include", "src/nt", "src/wdm") + SETUP_WINDOW
CLIENT = ("src/core", "src/include", "src/win32")
STEPS = [
    Step("junctions", 5, [py("src/wdm/test/timports.py", "--junctions")], early=True),
    Step("pin", 3, [["powershell", "-NoProfile", "-ExecutionPolicy", "Bypass", "-File",
                     "scripts/check-platform-pin.ps1", "-PlatformDir", "{platform}"]], early=True),
    Step("checks", 30, [py("scripts/check_names.py"), py("scripts/check_settings.py"), py("scripts/check_setup.py"),
                        py("src/wdm/check_ids.py"), py("src/wdm/test/tids.py"),
                        py("src/win32/test/check-strings.py"), py("src/wdm/usbpad/test/apple_inf.py")], early=True),
    Step("log-keys", 30, [py("scripts/check_log_keys.py")], early=True, inputs=("scripts", "src")),
    Step("core", 30, [py("scripts/check_core.py")], early=True,
         inputs=("scripts", "src")),
    Step("build-id", 3, [py("scripts/test_gen_build_id.py", "{tmp}")], history=True, early=True),
    Step("kit", 120, [py("scripts/cut-build.py", "--platform-dir", "{platform}")],
         history=True, platform=True, early=True, jobs=4),
    # Four tests make symbolic links, which Windows allows few accounts.
    Step("package", 90, [py("scripts/test_package.py", "-v")], history=True, may_skip=(
        "PackageTests.test_build_source_symlink", "PackageTests.test_linked_output_file",
        "PackageTests.test_repo_source_symlink", "PackageTests.test_source_escapes_build_root")),
    # Four of these need the serial probe, a staged folder and the profiles of a guest rig: owed here, by hand for a release.
    Step("guest-judges", 80, guest_tests(),
         inputs=("tests/guests", "src/vxd", "src/wdm") + CLIENT),
    Step("calibhost", 60, [py("src/wdm/test/calibhost.py", mode, "--output-dir", "{tmp}/" + mode)
                           for mode in ("capture", "start", "mutations", "core")],
         inputs=("src/wdm",) + SHARED + NT),
    Step("nt-host", 550, [py("src/nt/test/hosttest.py")], history=True),
    # The one reading that needs a Japanese Windows, in two builds of the test.
    Step("win32", 180, [cmd(r"src\win32\test\test.cmd")], may_skip=(
        "SKIP DBCS private name trail-byte fixture requires ANSI code page 932",) * 2),
    Step("nt-setup-images", 30, [py("src/nt/setup/build.py"),
                                 py("src/nt/setup/test/tentry_build.py", "out/host/nt/setup"),
                                 [sys.executable, "-I", "src/nt/setup/test/tx64_native.py", "out/host/nt/setup"]],
         inputs=NT_SETUP + ("src/win32",)),
    Step("launch", 30, [py("src/win32/launch/build.py", "--host-test")],
         inputs=("src/nt/setup", "src/vxd/installer", "src/win32")),
    Step("setupwiz", 40, [cmd(r"src\win32\setupwiz\test\build.cmd"),
                          py("src/win32/test/test_wizard.py", "--watcom", "{WATCOM}", "--temp-root", "{tmp}")],
         inputs=("src/include", "src/win32")),
    Step("pad", 120, [cmd(r"src\vxd\pad95\build.cmd"), py("src/vxd/pad95/test/pad95test.py"),
                      py("src/wdm/pad/build.py", "both", "--tools"), py("src/wdm/pad/build.py", "legacy"),
                      py("src/wdm/pad/test/padtest.py")],
         inputs=("src/core", "src/include", "src/vxd/pad95", "src/wdm")),
    Step("usb-drivers", 120, [py("src/wdm/usbpad/build.py", "both"), py("src/wdm/test/tcff3drv.py"),
                              py("src/wdm/test/tfnodedrv.py"), py("src/wdm/test/tp14sdrv.py"),
                              py("src/core/ps2/test/trace/run-l1.py", "{tmp}/l1", "--platform", "{platform}")],
         inputs=("src/vxd", "src/wdm") + SHARED + NT),
    # One comparison needs core/usb.h of the snapshot, which this repository does not hold: owed, by hand for a release.
    Step("vxd", 60, [cmd(r"src\vxd\test\test.cmd")], env={"RDCH_SETUP9X_APART": "1"}, history=True),
    Step("vxd-modules", 60, [py("src/vxd/test/modtest.py")],
         inputs=("docs/provenance",) + SHARED + NT + VXD),
    Step("helper", 30, [cmd(r"src\vxd\installer\build9x.cmd"), cmd(r"src\vxd\installer\di\test\run.cmd")],
         history=True),
    nt("catalog", 15, history=True), nt("facts", 360, jobs=4, inputs=NT_SETUP),
    nt("ports", 730, jobs=4, inputs=NT_SETUP + ("src/win32", "tests/guests")),
    nt("records", 2900, jobs=4, inputs=NT_SETUP),
    nt("plan", 2900, jobs=4, inputs=NT_SETUP), nt("s5", 4000, jobs=8, inputs=NT_SETUP),
    nt("entry-run", 10, inputs=NT_SETUP),
    nt("entry-mutants", 160, inputs=NT_SETUP), nt("entry-shell", 180, inputs=NT_SETUP),
    nt("entry-touch", 4800, jobs=4, inputs=("qemu-models", "scripts", "src", "tests/guests")),
    nt("entry-registry", 20, inputs=NT_SETUP), nt("entry-host", 20, inputs=NT_SETUP),
    wsl("engine-9x", 20, "sh", "src/core/engine/dos9x/test/build.sh", inputs=SHARED + VXD),
    wsl("calib", 6, "sh", "src/core/calib/test/build.sh", inputs=SHARED),
    wsl("calib-dos", 2, "sh", "src/core/calib/test/build.sh", "--dos", inputs=SHARED),
    wsl("status", 3, "sh", "src/core/status/test/build.sh", inputs=SHARED),
    wsl("kinds", 2, "sh", "src/core/kinds/test/build.sh", inputs=("docs/design",) + SHARED + NT + VXD),
    wsl("kinds-altered", 200, "python3", "src/core/kinds/test/altered.py", "{tmp}/altered",
        inputs=("docs/design",) + SHARED + NT + VXD),
    wsl("askfirst", 100, "sh", "src/core/i2chid/dos9x/test/askfirst.sh", "{tmp}/askfirst", inputs=SHARED + VXD),
    wsl("hid-parse", 8, "sh", "src/core/hid/test/test-hid.sh", "{tmp}/hid", env={"NASM": "nasm"}, inputs=SHARED + NT),
    wsl("hid-hold", 1, "sh", "src/core/hid/test/test-hold.sh", "{tmp}/hold", env={"NASM": "nasm"}, inputs=SHARED),
    wsl("hid-golden", 1, "sh", "src/core/hid/test/trace/run-trace.sh", "--check-golden", inputs=SHARED),
    wsl("hid-trace", 24, "sh", "src/core/hid/test/trace/run-trace.sh", inputs=SHARED + NT + VXD),
    wsl("kbc-options", 1, "sh", "src/core/ps2/dos9x/test/run-kbcopt.sh", inputs=SHARED),
    wsl("trackpoint", 170, "python3", PS2 + "run-tptpset.py", "{tmp}/tptp", inputs=("src",)),
    wsl("platgen", 3, "sh", "src/core/platgen/test/build.sh", inputs=SHARED + VXD),
    wsl("store-win32", 3, "sh", "src/win32/store/test/build.sh", inputs=CLIENT),
    wsl("tray", 31, "sh", "src/win32/rdchmon/test/build.sh", inputs=CLIENT),
    wsl("calcli", 69, "sh", "src/win32/calcli/test/build.sh", inputs=CLIENT),
    wsl("diag", 300, "sh", "src/core/diag/test/build.sh", where="mnt", env={"WATCOM": "{WATCOM}"},
        inputs=("scripts", "src")),
    wsl("ps2-trace", 209, "sh", PS2 + "trace/run-trace.sh",
        env={"CPATH": "{platform}/include", "PS2_TRACE_OUT": "{tmp}/trace"}, inputs=("qemu-models/hw", "src")),
    wsl("ps2-mutations", 35, "python3", PS2 + "trace/run-mutations.py", "{tmp}/mut",
        inputs=("qemu-models/hw", "src")),
    wsl("ps2-history", 1, "python3", PS2 + "trace/legacy-history.py", "{tmp}", inputs=("src",)),
    wsl("settings-golden", 2, "sh", "src/nt/test/settings-golden/run-fixture.sh",
        env={"PLATFORMDIR": "{settings-platform}"}, inputs=SHARED + NT),
    wsl("usbpad-core", 39, "sh", "src/core/usbpad/test/build.sh", inputs=SHARED + NT),
    wsl("usbpad-apple", 25, "sh", "src/core/usbpad/test/apple.sh", inputs=SHARED + NT),
    wsl("usbpad-driver", 5470, "sh", "src/wdm/usbpad/test/host/build.sh", jobs=4,
        inputs=("scripts/side-by-side.sh", "src/wdm") + SHARED + NT),
    wsl("store", 626, "sh", "src/core/store/test/build.sh", inputs=SHARED),
    wsl("touch", 227, "sh", "src/core/touch/test/host/build.sh", inputs=SHARED + NT + ("src/wdm", "tests", "docs")),
    *(wsl("pads-" + name, seconds, "python3", PS2 + "run-fam%s.py" % name, "{tmp}/" + name,
          inputs=("qemu-models/hw", "src")) for name, seconds in
      (("all", 23), ("alps", 106), ("cysb", 10), ("dev", 16), ("focal", 56), ("synel", 5), ("vmm", 4))),
    wsl("vxd-wsl", 600, "sh", "src/vxd/test/build.sh", where="mnt",
        env={"WATCOM": "{WATCOM}", "NASM": "{NASM}", "RDCH_BUILD_ID_APART": "1"}),
    Step("i2c-altered", 200, [At(py("src/vxd/test/modtest.py", "--i2c"), windows=True),
                              sh("src/core/i2chid/dos9x/test/i2ctouch-mutants.sh")], where="mnt",
         inputs=("docs/provenance",) + SHARED + NT + VXD),
    *(Step("setup9x-" + part, seconds, [cmd(r"src\vxd\installer\test\run-s9x.cmd", part)], jobs=jobs,
           inputs=("src/core", "src/include", "src/nt/setup", "src/vxd", "src/wdm") + SETUP_WINDOW)
      for part, seconds, jobs in (("95", 3600, 4), ("98ME", 3500, 4), ("rest", 10, 1))),
]


def tests_left_out(text):
    """What a step's log says was not run: the name and reason of each skipped
    unittest (-v prints them), and the lines of the other suites, which begin with SKIP."""
    lines, found, named = text.splitlines(), [], 0
    for number, line in enumerate(lines):
        reason = re.search(r"\.\.\. skipped (['\"].*)", line)
        if reason:
            # A test with a description has its name on the line before.
            for place in (line, lines[number - 1] if number else ""):
                name = re.match(r"\w+ \(([\w.]+)\)", place)
                if name:
                    named += 1
                    found.append((".".join(name[1].split(".")[-2:]), reason[1]))
                    break
        elif re.match(r"\s*SKIP |.*, skipping StaticInstall", line):
            found.append((line.strip(), ""))
    count = sum(int(n) for n in re.findall(r"^OK \(.*?skipped=(\d+)", text, re.M))
    if count != named:
        found.append(("%d skipped tests, %d with a name" % (count, named), ""))
    return found


def digest(*parts):
    h = hashlib.sha256()
    for part in parts:
        h.update(json.dumps(part, sort_keys=True).encode() + b"\n")
    return h.hexdigest()


def file_hash(path):
    with open(path, "rb") as f:
        return hashlib.file_digest(f, "sha256").hexdigest()


def folder_hash(folder):
    """Every file's name and content."""
    paths = sorted(p for p in Path(folder).rglob("*") if p.is_file())
    with ThreadPoolExecutor(8) as pool:
        return digest([[p.relative_to(folder).as_posix(), h] for p, h in zip(paths, pool.map(file_hash, paths))])


def git(*args, cwd=ROOT):
    return subprocess.run(["git", "--no-optional-locks", *args], cwd=cwd, check=True, capture_output=True,
                          stdin=subprocess.DEVNULL).stdout.decode("utf-8")


def checkout(source, commit, place):
    """The commit checked out in place, a repository that borrows every object
    of source: a clone would leave out the old commits a test reads by name."""
    place.mkdir(parents=True)
    git("init", "-q", str(place))
    common = Path(source) / git("rev-parse", "--git-common-dir", cwd=source).strip()
    (place / ".git/objects/info/alternates").write_text((common / "objects").resolve().as_posix() + "\n", newline="\n")
    if (common / "shallow").is_file():
        shutil.copyfile(common / "shallow", place / ".git/shallow")
    git("update-ref", "--no-deref", "HEAD", commit, cwd=place)
    git("checkout", "-q", "-f", "HEAD", cwd=place)


def overlay(source, files, tree):
    """The files of source over the commit checked out in tree, and no other."""
    for name in set(git("ls-files", "-z", cwd=tree).split("\0")) - set(files) - {""}:
        (tree / name).unlink()
    for name in files:
        copy(source / name, tree / name)


def processor_times():
    """Idle and whole processor time of this PC so far."""
    idle, kernel, user = (ctypes.c_ulonglong() for _ in range(3))
    ctypes.WinDLL("kernel32").GetSystemTimes(ctypes.byref(idle), ctypes.byref(kernel), ctypes.byref(user))
    return idle.value, kernel.value + user.value


def wsl_path(path):
    path = Path(path).resolve()
    return "/mnt/" + path.drive[0].lower() + path.as_posix()[2:]


def wsl_works():
    try:
        return wsl_run("true").returncode == 0
    except OSError:
        return False


def wsl_run(script, **more):
    return subprocess.run(["wsl.exe", "-e", "bash", "-c", script], capture_output=True, text=True, encoding="utf-8",
                          errors="replace", stdin=subprocess.DEVNULL, **more)


class Job:
    """A Windows job object: the processor time of a command with all it
    started, and their end when the command is stopped."""

    def __init__(self):
        k = self.k = ctypes.WinDLL("kernel32", use_last_error=True)
        k.CreateJobObjectW.restype = ctypes.c_void_p
        for name in ("AssignProcessToJobObject", "TerminateJobObject", "QueryInformationJobObject", "CloseHandle"):
            getattr(k, name).argtypes = None
        self.handle = ctypes.c_void_p(k.CreateJobObjectW(None, None))

    def add(self, process):
        if not self.k.AssignProcessToJobObject(self.handle, ctypes.c_void_p(int(process._handle))):
            raise ctypes.WinError(ctypes.get_last_error())

    def seconds(self):
        info = (ctypes.c_longlong * 6)()
        self.k.QueryInformationJobObject(self.handle, 1, ctypes.byref(info), ctypes.sizeof(info), None)
        return (info[0] + info[1]) / 1e7

    def stop(self):
        self.k.TerminateJobObject(self.handle, 1)

    def close(self):
        self.k.CloseHandle(self.handle)


class Gate:
    def __init__(self, args):
        self.args = args
        given = Path(os.path.abspath(args.out))
        for place in (given, given / "logs", given / "w"):  # before resolve() hides a link
            if place.is_symlink() or place.is_junction():
                raise SystemExit("gate: %s is a link" % place)
        self.out = given.resolve()
        self.left_out = []
        self.logs = self.out / "logs"
        self.work = self.out / "w"
        self.lock = threading.Lock()
        self.stopping = None
        self.live = {}
        self.results = {}
        self.passed_file = self.out / "passed.json"
        self.passed = {}

    def say(self, text):
        with self.lock:
            print(text, flush=True)

    # What the steps get, and the hash of it.

    def prepare(self):
        # This folder is emptied: it must be new, or one this script made.
        if self.out.exists() and any(self.out.iterdir()) and not (self.out / "rdch-gate.lock").is_file():
            raise SystemExit("gate: %s holds something else; give an --out of its own" % self.out)
        for place in (ROOT, Path(self.args.platform_dir).resolve()):
            if place == self.out or self.out in place.parents:
                raise SystemExit("gate: --out holds %s" % place)
        for name in ("logs", "w"):
            (self.out / name).mkdir(parents=True, exist_ok=True)
        # Another run would take the folders away from under this one's steps.
        self.held = open(self.out / "rdch-gate.lock", "w")
        try:
            msvcrt.locking(self.held.fileno(), msvcrt.LK_NBLCK, 1)
        except OSError:
            raise SystemExit("gate: another run works in %s; give this one its own --out" % self.out)
        for left in self.work.iterdir():
            remove(left)
        if self.passed_file.exists():
            self.passed = json.loads(self.passed_file.read_text())
        self.pin = (ROOT / "src/platform.commit").read_text().strip()
        self.commit = git("rev-parse", "HEAD").strip()
        self.files = [n for n in git("ls-files", "-z", "--cached", "--others", "--exclude-standard").split("\0")
                      if n and (ROOT / n).is_file()]
        self.changed = bool(git("status", "--porcelain", "--untracked-files=all").strip())
        if self.args.release and self.changed:
            raise SystemExit("gate: --release takes a tree with everything committed")
        # What is hashed and what the steps get is this copy, whatever is edited meanwhile.
        self.source = self.out / "source"
        remove(self.source)
        checkout(ROOT, self.commit, self.source)
        if self.changed:
            overlay(ROOT, self.files, self.source)
        with ThreadPoolExecutor(8) as pool:
            self.hashes = dict(zip(self.files, pool.map(lambda n: file_hash(self.source / n), self.files)))
        self.platform = self.clone_platform(self.out / "platform")
        self.need_wsl = any(s.where != "win" for s in self.args.steps)
        self.has_wsl = self.need_wsl and bool(os.environ.get("WATCOM_LINUX")) and wsl_works()
        self.common = {"script": file_hash(__file__), "platform": self.pin,
                       "windows": list(sys.getwindowsversion()[:3]), "python": sys.version,
                       "packages": sorted("%s %s" % (d.name, d.version) for d in importlib.metadata.distributions()),
                       "git": git("--version"),
                       "kits": {name: folder_hash(os.environ[name]) for name in KITS}}
        if self.has_wsl:
            self.prepare_wsl()

    def clone_platform(self, place):
        """A clean checkout of the pinned platform commit, with its history, from the one given."""
        remove(place)
        checkout(self.args.platform_dir, self.pin, place)
        return place

    def prepare_wsl(self):
        """The platform as plain files on WSL's own disk: the pinned commit, and
        the one the settings readings were recorded against."""
        made = wsl_run("mktemp -d /tmp/rdch-gate-XXXXXX")
        self.linux = made.stdout.strip()
        if made.returncode or not self.linux.startswith("/tmp/rdch-gate-"):
            raise SystemExit("gate: WSL does not run: " + made.stdout + made.stderr)
        for commit in (self.pin, SETTINGS_PIN):
            name = "platform-" + commit
            archive = self.out / (name + ".tar")
            git("archive", "--format=tar", "-o", str(archive), commit, cwd=self.platform)
            done = wsl_run("mkdir %s/%s && tar -xf '%s' -C %s/%s" % (
                self.linux, name, wsl_path(archive), self.linux, name))
            archive.unlink()
            if done.returncode:
                raise SystemExit("gate: " + done.stderr)
        # The versions of every installed package, and the Linux Open Watcom's files.
        tools = wsl_run("uname -r; dpkg-query -W; cd '%s' && find . -type f -print0 | sort -z | xargs -0 sha256sum"
                        % os.environ["WATCOM_LINUX"])
        if tools.returncode:
            raise SystemExit("gate: WATCOM_LINUX: " + tools.stderr)
        self.common["linux"] = digest(tools.stdout)

    def tree_files(self, step):
        return self.files if self.args.inputs else self.step_files(step)

    def step_files(self, step):
        if "." in step.inputs:
            return self.files

        def below(name, place):
            return name == place or name.startswith(place + "/")
        given = [i for i in step.inputs if i[0] != "-"]
        left_out = [i[1:] for i in step.inputs if i[0] == "-"]
        for place in given + left_out:
            if not any(below(n, place) for n in self.files):
                raise SystemExit("gate: %s: no input %s" % (step.name, place))
        return [n for n in self.files if any(below(n, i) for i in given) and not any(below(n, i) for i in left_out)]

    def key(self, step):
        return digest(self.common, step.described(), [[n, self.hashes[n]] for n in self.step_files(step)],
                      self.commit if step.history else None)

    # One step.

    def make_tree(self, step, folder):
        tree = folder / "t"
        if step.history:
            checkout(ROOT, self.commit, tree)
            if self.changed:
                overlay(self.source, self.files, tree)
        else:
            for name in self.tree_files(step):
                copy(self.source / name, tree / name)
        (folder / "x").mkdir()
        return tree

    def environment(self, step, jobs):
        """This session's variables without those that change what a build script or a compiler does."""
        env = {k: v for k, v in os.environ.items()
               if not k.upper().startswith(("PYTHON", "RDCH_", "RDCHDI_", "RDCTSER_", "WCL", "WCC", "WLINK", "PS2_", "I2C_", "STEPA_", "SOURCE_DATE"))
               and k.upper() not in ("CL", "_CL_", "LINK", "_LINK_", "INCLUDE", "LIB", "OUT", "OUTDIR", "S9X_SAMPLE_LOG")}
        env.update(PYTHONDONTWRITEBYTECODE="1", PYTHON_COLORS="0", RDCH_JOBS=str(jobs), GIT_CEILING_DIRECTORIES=str(self.work))
        # A PC may keep the import checks' package beside Python; its version is in the key ("packages").
        package = importlib.util.find_spec("pefile")
        if package and "PYTHONPATH" in os.environ:
            env["PYTHONPATH"] = str(Path(package.origin).parent)
        return env

    def run_step(self, step, jobs, log):
        folder = self.work / step.name
        remove(folder)
        folder.mkdir()
        tree = self.make_tree(step, folder)
        platform = self.clone_platform(folder / "p") if step.platform else self.platform
        places = dict(tmp=str(folder / "x"), platform=str(platform), tree=str(tree),
                      **{name: os.environ[name] for name in KITS})
        env = self.environment(step, jobs)
        env.update({k: v for k, v in os.environ.items() if k in KITS},
                   PLATFORMDIR=str(platform), TEMP=places["tmp"], TMP=places["tmp"], TMPDIR=places["tmp"])
        env["PATH"] = os.pathsep.join([os.environ["WATCOM"] + r"\binnt64", os.environ["WATCOM"] + r"\binnt", env["PATH"]])
        if self.args.inputs:
            for name in self.tree_files(step):
                os.utime(tree / name, (UNREAD, (tree / name).stat().st_mtime))
        cpu = 0.0
        for command in step.commands:
            if step.where == "win" or command.windows:
                more = {k: fill(v, places) for k, v in step.env.items()} if step.where == "win" else {}
                code, used = self.run_windows([fill(a, places) for a in command.argv], tree / command.folder,
                                              dict(env, **more), log, step)
            else:
                code, used = self.run_linux(step, command, folder, tree, jobs, log)
            cpu += used
            if code:
                return code, cpu
        if self.args.inputs:
            found = sorted(set(self.files).intersection(step.read)) if step.where == "wsl" else [
                n for n in self.files if (tree / n).is_file() and (tree / n).stat().st_atime > UNREAD + 1]
            (self.logs / (step.name + ".inputs")).write_text("\n".join(found) + "\n")
            hidden = sorted(set(found) - set(self.step_files(step)))
            if hidden:
                log.write(("gate: the step reads files its inputs do not name: %s\n" % " ".join(hidden[:20])).encode())
                return 1, cpu
        return 0, cpu

    def run_windows(self, argv, cwd, env, log, step):
        log.write(("== " + " ".join(argv) + "\n").encode())
        log.flush()
        job = Job()
        try:
            process = subprocess.Popen(argv, cwd=cwd, env=env, stdin=subprocess.DEVNULL, stdout=log,
                                       stderr=subprocess.STDOUT, creationflags=CREATE_SUSPENDED)
            job.add(process)
            ctypes.WinDLL("ntdll").NtResumeProcess(ctypes.c_void_p(int(process._handle)))
            with self.lock:
                self.live[step.name] = job
            try:
                code = process.wait(step.limit)
            except subprocess.TimeoutExpired:
                log.write(b"gate: over the time limit\n")
                code = 1
            finally:
                with self.lock:
                    del self.live[step.name]
            used = job.seconds()
            job.stop()  # nothing a command left behind outlives it
            process.wait()
            return code, used
        finally:
            job.close()

    def run_linux(self, step, command, folder, tree, jobs, log):
        """In WSL the tree is copied to WSL's own disk, many times faster than /mnt."""
        home = "%s/%s" % (self.linux, step.name)
        places = {"tmp": home + "/x", "platform": "%s/platform-%s" % (self.linux, self.pin),
                  "settings-platform": "%s/platform-%s" % (self.linux, SETTINGS_PIN),
                  **{name: os.environ[name] for name in KITS}}
        env = {"PLATFORMDIR": places["platform"], "WATCOM": os.environ["WATCOM_LINUX"], "TMPDIR": places["tmp"],
               "RDCH_JOBS": str(jobs), "PYTHONDONTWRITEBYTECODE": "1"}
        if step.where == "mnt":
            env.pop("WATCOM")
            env["PLATFORMDIR"] = wsl_path(self.platform)
            start = "mkdir -p {0}/x; cd {1}".format(home, quote(wsl_path(tree)))
        else:
            archive = folder / "tree.tar"
            with tarfile.open(archive, "w") as tar:
                for name in self.tree_files(step):
                    tar.add(tree / name, name)
            start = "mkdir -p {0}/x {0}/t && tar -xf {1} -C {0}/t && cd {0}/t".format(home, quote(wsl_path(archive)))
        env.update({k: fill(v, places) for k, v in step.env.items()})
        line = " ".join("%s=%s" % (k, quote(v)) for k, v in env.items())
        argv = " ".join(quote(fill(a, places)) for a in command.argv)
        log.write(("== " + argv + "\n").encode())
        log.flush()
        listed = ""
        if self.args.inputs and step.where == "wsl":
            start += " && find . -type f -exec touch -a -d @%d {} +" % UNREAD
            listed = "find {0}/t -type f -newerat @{1} -printf '%P\\n' | sort > {0}.read\n".format(home, UNREAD + 1)
        # An empty PATH entry list of Windows would let a Windows tool stand in for a Linux one; "mnt" steps need them.
        path = "" if step.where == "mnt" else "PATH=/usr/local/bin:/usr/bin:/bin "
        script = ("{start} || exit 1\ncd {folder}\ntimeout -k 10 {limit} env {path}{line} {argv} </dev/null 2>&1\n"
                  "code=$?\ntimes > {home}.times\n{listed}rm -rf {home}\nexit $code").format(
                      start=start, folder=quote(command.folder), limit=step.limit, path=path, line=line, argv=argv, home=home,
                      listed=listed)
        process = subprocess.Popen(["wsl.exe", "-e", "bash", "-c", script], stdin=subprocess.DEVNULL, stdout=log,
                                   stderr=subprocess.STDOUT)
        code = process.wait()
        spent = re.findall(r"(\d+)m([\d.]+)s", wsl_run("cat %s.times; rm -f %s.times" % (home, home)).stdout)
        if listed:
            step.read = wsl_run("cat %s.read; rm -f %s.read" % (home, home)).stdout.splitlines()
        return code, sum(int(m) * 60 + float(s) for m, s in spent)

    def run_logged(self, step, jobs):
        started = time.time()
        log_file = self.logs / (step.name + ".log")
        cpu = 0.0
        with open(log_file, "wb") as log:
            try:
                code, cpu = self.run_step(step, jobs, log)
            except Exception as error:
                log.write(("gate: %s: %s\n" % (type(error).__name__, error)).encode())
                code = 1
        # A suite that leaves a check out says so.
        found = tests_left_out(log_file.read_bytes().decode("utf-8", "replace"))
        if code == 0 and Counter(name for name, _ in found) - Counter(step.may_skip):
            code = NOT_RUN
        skipped = [": ".join(filter(None, one)) for one in found]
        state = "passed" if code == 0 else "NOT RUN HERE" if code == NOT_RUN else "FAILED"
        lines = log_file.read_bytes().count(b"\n")
        with self.lock:
            self.results[step.name] = state
            # A whole tree has files the key does not name: a pass there proves nothing for the declared ones.
            declared = not self.args.inputs or "." in step.inputs
            if declared or state != "passed":
                self.passed.pop(step.name, None)
            if declared and state == "passed":
                self.passed[step.name] = {"key": step.key, "seconds": round(time.time() - started), "lines": lines,
                                          "left_out": skipped}
            temporary = self.passed_file.with_suffix(".new")
            temporary.write_text(json.dumps(self.passed, indent=1))
            os.replace(temporary, self.passed_file)
        self.say("%-12s %-16s %5.0f s, processor %5.0f s, %d lines" % (state, step.name, time.time() - started, cpu, lines)
                 + ("" if state == "passed" else ", " + str(log_file)))
        for line in skipped:
            self.say("    left out: " + line)
            self.left_out.append("%s: %s" % (step.name, line))
        if state == "FAILED":
            print_end(log_file)
            if not self.args.keep_going or step.early:
                self.stopping = step.name
        if not self.args.keep and state != "FAILED":
            remove(self.work / step.name)

    def run(self):
        self.prepare()
        waiting = []
        for step in self.args.steps:
            if step.where != "win" and not self.has_wsl:
                self.results[step.name] = "NOT RUN HERE"
                self.say("%-12s %-16s needs WSL and WATCOM_LINUX" % ("NOT RUN HERE", step.name))
                continue
            step.key = self.key(step)
            before = self.passed.get(step.name)
            if before and before["key"] == step.key and not self.args.force:
                self.results[step.name] = "unchanged"
                self.say("%-12s %-16s passed before with the same inputs, %d lines" % (
                    "unchanged", step.name, before["lines"]))
                self.left_out += ["%s: %s" % (step.name, line) for line in before["left_out"]]
            else:
                waiting.append(step)
        # The early steps, the shortest first: they fail most often. Then the longest, so that none is left alone at the end.
        waiting.sort(key=lambda s: (not s.early, s.seconds if s.early else -s.seconds))
        early = {s.name for s in waiting if s.early}
        free = self.args.jobs
        running = {}
        while waiting or running:
            for name, (thread, jobs) in list(running.items()):
                if not thread.is_alive():
                    free += jobs
                    del running[name]
                    early.discard(name)
            if self.stopping:
                waiting = []
            for step in list(waiting):
                if free < 1 or early and not step.early:
                    break
                jobs = max(1, min(step.jobs, free))
                if jobs < min(step.jobs, self.args.jobs) // 2:
                    continue  # a wide step waits for more than a crumb
                waiting.remove(step)
                free -= jobs
                thread = threading.Thread(target=self.run_logged, args=(step, jobs))
                thread.start()
                running[step.name] = thread, jobs
            time.sleep(0.2)

    def stop(self):
        self.stopping = "stopped"
        with self.lock:
            for job in self.live.values():
                job.stop()

    def close(self):
        if getattr(self, "linux", None):
            # The pattern must not fit the shell that runs it.
            wsl_run("pkill -KILL -f '%s/'" % self.linux.replace("/tmp/r", "/tmp/[r]"))
            wsl_run("rm -rf '%s'" % self.linux)


CREATE_SUSPENDED = 4
UNREAD = 978307200  # an access time in the past, which reading a file moves on


def fill(text, places):
    """{name} of a step's text; a name that is not known stays an error."""
    return re.sub(r"\{([\w-]+)\}", lambda m: places[m.group(1)], text)


def quote(text):
    return "'" + str(text).replace("'", "'\\''") + "'"


def copy(source, target):
    target.parent.mkdir(parents=True, exist_ok=True)
    shutil.copyfile(source, target)


def remove(path):
    """A file or a folder with its read-only files. A folder link goes, never what it points to."""
    path = Path(path)

    def writable(function, name, _):
        os.chmod(name, 0o700)
        function(name)
    if path.is_dir() and not path.is_symlink() and not path.is_junction():
        shutil.rmtree(path, onexc=writable)
    elif path.is_junction():
        path.rmdir()
    elif path.exists() or path.is_symlink():
        path.unlink()


def print_end(log_file, lines=25):
    for line in log_file.read_bytes().decode("utf-8", "replace").splitlines()[-lines:]:
        print("    " + line, flush=True)


def on_own_desktop():
    """Runs this command again on a desktop that is not shown: several tests
    make windows, and those must not take the keyboard from whoever works on
    this PC."""
    user, kernel = ctypes.WinDLL("user32", use_last_error=True), ctypes.WinDLL("kernel32", use_last_error=True)
    user.CreateDesktopW.restype = ctypes.c_void_p
    desktop = user.CreateDesktopW("rdch-gate", None, None, 0, 0x10000000, None)
    if not desktop:
        print("gate: no desktop of its own: %s" % ctypes.WinError(ctypes.get_last_error()), flush=True)
        os.environ["RDCH_GATE_DESKTOP"] = "none"
        return subprocess.call([sys.executable, "-B", __file__, *sys.argv[1:]])
    start = (ctypes.c_void_p * 13)()  # STARTUPINFOW of 64-bit Windows: 104 bytes, the desktop's name third
    name = ctypes.create_unicode_buffer("rdch-gate")
    ctypes.cast(start, ctypes.POINTER(ctypes.c_uint32))[0] = ctypes.sizeof(start)
    start[2] = ctypes.addressof(name)
    made = (ctypes.c_void_p * 3)()
    os.environ["RDCH_GATE_DESKTOP"] = "1"
    line = ctypes.create_unicode_buffer(subprocess.list2cmdline([sys.executable, "-B", __file__, *sys.argv[1:]]))
    if not kernel.CreateProcessW(None, line, None, None, True, 0, None, None, start, made):
        raise ctypes.WinError(ctypes.get_last_error())
    process = ctypes.c_void_p(made[0])
    while kernel.WaitForSingleObject(process, 500) == 0x102:
        pass
    code = ctypes.c_uint32()
    kernel.GetExitCodeProcess(process, ctypes.byref(code))
    return code.value


def main():
    names = [s.name for s in STEPS]
    assert len(set(names)) == len(names)
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("names", nargs="*", metavar="NAME", help="the steps to run; without a name, all")
    parser.add_argument("--list", action="store_true", help="print the steps and end")
    parser.add_argument("--jobs", type=int, default=max(1, (os.cpu_count() or 2) // 2), help="processes at once")
    parser.add_argument("--force", action="store_true", help="run a step also when nothing changed since it passed")
    parser.add_argument("--release", action="store_true", help="every step, forced, from a committed tree")
    parser.add_argument("--keep-going", action="store_true", help="after a failure begin the other steps too")
    parser.add_argument("--keep", action="store_true", help="leave the folders the steps ran in")
    parser.add_argument("--inputs", action="store_true",
                        help="whole trees; write the files each step read to NAME.inputs in the log folder")
    parser.add_argument("--platform-dir", type=Path, default=os.environ.get("PLATFORMDIR"))
    parser.add_argument("--out", type=Path, default=ROOT / "out/g", help="logs, results and the steps' folders")
    args = parser.parse_args()
    if args.jobs < 1:
        parser.error("--jobs takes 1 or more")
    unknown = [n for n in args.names if n not in names]
    if unknown:
        parser.error("no step " + ", ".join(unknown))
    args.steps = [s for s in STEPS if not args.names or s.name in args.names]
    if args.list:
        for s in args.steps:
            print("%-16s %s" % (s.name, "; ".join(" ".join(c.argv) for c in s.commands)))
        return 0
    if args.release:
        if args.names:
            parser.error("--release runs every step")
        args.inputs = True
    args.force = args.force or args.inputs  # only a run can show what a step reads
    missing = [name for name in KITS if not os.environ.get(name)]
    if missing or args.platform_dir is None:
        parser.error("set " + ", ".join(missing or ["PLATFORMDIR or --platform-dir"]))
    if not os.environ.get("RDCH_GATE_DESKTOP"):
        return on_own_desktop()
    gate = Gate(args)
    started = time.time()
    idle, whole = processor_times()
    try:
        gate.run()
    except KeyboardInterrupt:
        gate.stop()
        raise SystemExit("gate: stopped")
    finally:
        gate.close()
    states = list(gate.results.values())
    left = [s.name for s in args.steps if s.name not in gate.results]
    failed = [n for n, state in gate.results.items() if state == "FAILED"]
    owed = [n for n, state in gate.results.items() if state == "NOT RUN HERE"]
    idle, whole = (now - then for now, then in zip(processor_times(), (idle, whole)))
    print("gate: %d steps in %.0f s, %d at once, this PC's processors %.0f %% busy: %d passed, %d unchanged, "
          "%d failed, %d not run here, %d not begun" % (
        len(args.steps), time.time() - started, args.jobs, 100 * (1 - idle / max(1, whole)), states.count("passed"), states.count("unchanged"), len(failed),
        len(owed), len(left)))
    for text, group in (("failed", failed), ("not run here, still owed", owed), ("not begun", left)):
        if group:
            print("gate: %s: %s" % (text, " ".join(sorted(group))))
    for line in gate.left_out:
        print("gate: left out by " + line)
    return 1 if failed or left else NOT_RUN if owed else 0


if __name__ == "__main__":
    raise SystemExit(main())
