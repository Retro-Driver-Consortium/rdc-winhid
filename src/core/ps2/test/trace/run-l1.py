# SPDX-License-Identifier: GPL-2.0-or-later
"""Replay the frozen PS/2 traces with the Windows build toolchains."""

import argparse
import os
from pathlib import Path
import re
import subprocess
import sys

sys.dont_write_bytecode = True
import trace


def run(args, folder, env, log):
    with log.open("ab") as output:
        output.write((subprocess.list2cmdline(list(map(str, args))) + "\n").encode("ascii"))
        result = subprocess.run(args, cwd=folder, env=env, stdout=subprocess.PIPE,
                                stderr=subprocess.STDOUT, timeout=120)
        output.write(result.stdout)
    if result.returncode:
        raise RuntimeError(f"{Path(args[0]).name} exited {result.returncode}. See {log}")
    return result.stdout


def compile_fixture(build, platform, job):
    group, fixture, sources, flags, includes = job
    folder = build / group / fixture.stem
    folder.mkdir(parents=True)
    log = folder / "build.log"
    env = os.environ.copy()
    env.update(TEMP=str(folder), TMP=str(folder))
    for option in ("CL", "_CL_", "LINK", "_LINK_", "WCC386", "WCL386"):
        env.pop(option, None)
    paths = trace.fixture_paths(build, group, fixture, sources)
    defines = [flag for flag in flags if flag.startswith("-D") and
               flag not in ("-DUSB_HARNESS", "-D_vsnprintf=vsnprintf")]
    includes = [trace.ROOT / path for path in includes]
    binary = folder / "fixture.exe"
    dependencies = set(paths)
    if group.startswith("dos9x-"):
        kit = Path(env["WATCOM"]).resolve()
        tools = kit / "binnt64"
        env.update(INCLUDE=str(kit / "h"), PATH=str(tools) + ";" + env["PATH"], WATCOM=str(kit))
        includes.extend((platform / "src/common/winusb9x", platform / "include"))
        base = [tools / "wcc386.exe", "-q", "-mf", "-s", "-ox", "-zp4", "-ei",
                *defines, *["-I=" + str(path) for path in includes]]
        objects = []
        for index, path in enumerate(paths):
            obj = f"part{index}.obj"
            options = (["-bt=nt", "-fi=" + str(trace.TRACE / "trace.h")] if index == 0
                       else ["-bt=windows", "-zl", "-wx", "-we"])
            output = run([*base, *options, "-fti", "-fo=" + obj, path], folder, env, log)
            dependencies.update(Path(name) for name in re.findall(
                r"Including file '([^']+)'", output.decode("ascii", "replace")))
            objects.append(obj)
        run([tools / "wcl386.exe", "-bt=nt", "-q", "-fe=" + str(binary), *objects],
            folder, env, log)
    else:
        if group == "nt-wdm-amd64":
            kit = Path(env["WINDDK71DIR"]).resolve()
            tools = kit / "bin/x86/amd64"
            headers = [kit / "inc/ddk", kit / "inc/api", kit / "inc/crt"]
            libs = [kit / "lib/Crt/amd64", kit / "lib/win7/amd64"]
            arch = ["/D_AMD64_=1", "/DAMD64=1", "/DNTDDI_VERSION=0x05020000",
                    "/D_WIN32_WINNT=0x0502"]
            dlls = []
        else:
            kit = Path(env["MSVC6DIR"]).resolve()
            ddk = Path(env["NTDDKDIR"]).resolve()
            tools = kit / "VC98/Bin"
            headers = [ddk / "inc", ddk / "inc/ddk", kit / "VC98/Include"]
            libs = [kit / "VC98/Lib"]
            arch = ["/Gz", "/D_X86_=1", "/Di386=1", "/D_WIN32_WINNT=0x0400"]
            dlls = [kit / "Common/MSDev98/Bin"]
        env.update(INCLUDE=os.pathsep.join(map(str, headers)), LIB=os.pathsep.join(map(str, libs)),
                   PATH=os.pathsep.join([str(tools), *map(str, dlls), env["PATH"]]))
        parity = trace.ROOT / "src/core/touch/test/host/parity-stubs"
        includes.remove(parity)
        includes.append(platform / "src/host/nt")
        command = [tools / "cl.exe", "/nologo", "/TC", "/Zp8", "/Oxs", "/Gy", "/W3",
                   "/DPS2_TRACE_DDK", "/D_BLDR_", "/DDBG=0", "/Dvsnprintf=_vsnprintf",
                   *arch, *defines, "/FI" + str(trace.TRACE / "trace.h"),
                   *["/I" + str(path) for path in includes]]
        if group == "nt-wdm-amd64":
            command.append("/showIncludes")
        output = run([*command, *paths, "/Fe" + str(binary), "/link", "/OPT:REF"],
                     folder, env, log)
        if group == "nt-wdm-amd64":
            dependencies.update(Path(name.strip()) for name in re.findall(
                r"including file: ([^\r\n]+)", output.decode("ascii", "replace")))
        else:
            # VC6 reports source and header paths in preprocessor line directives.
            for path in paths:
                run([*command, "/P", path], folder, env, log)
                output = (folder / (path.stem + ".i")).read_text(encoding="ascii", errors="replace")
                dependencies.update(Path(name.replace("\\\\", "\\")) for name in re.findall(
                    r'^#line \d+ "([^"]+)"', output, flags=re.M))
    result = subprocess.run([binary], cwd=folder, env=env, capture_output=True, timeout=120)
    (folder / "stdout.txt").write_bytes(result.stdout)
    (folder / "stderr.txt").write_bytes(result.stderr)
    (folder / "exit.txt").write_text(f"{result.returncode}\n", encoding="ascii")
    if result.returncode:
        raise RuntimeError(f"{group}/{fixture.stem} exited {result.returncode}. See {folder}")
    local = set()
    for path in dependencies:
        path = path.resolve()
        for base in (build, trace.ROOT):
            if path.is_relative_to(base):
                local.add(path.relative_to(base))
                break
    return trace.trace_header(group, local), result.stdout


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("output", type=Path, help="new build and capture directory")
    parser.add_argument("--platform", type=Path, required=True,
                        help="pinned platform checkout or export")
    args = parser.parse_args()
    build = args.output.resolve()
    build.mkdir(parents=True)
    run([sys.executable, "-B", trace.TRACE / "check-large.py", build], build, os.environ, build / "large.log")
    trace.check_golden(trace.TRACE / "golden", trace.TRACE / "golden-sha256.txt")
    trace.stage(build)
    platform = args.platform.resolve()
    jobs = trace.fixture_jobs(build)
    actual = build / "actual"
    trace.write_capture(actual, ((job[0], compile_fixture(build, platform, job)) for job in jobs))
    result = trace.compare(trace.TRACE / "golden", actual, trace.read_ledger(trace.TRACE / "ledger.txt"))
    if result == 0:
        print("All scenario bodies matched the frozen corpus and ledger.", flush=True)
    return result


if __name__ == "__main__":
    try:
        sys.exit(main())
    except (KeyError, OSError, RuntimeError, subprocess.TimeoutExpired, ValueError) as error:
        sys.exit(str(error))
