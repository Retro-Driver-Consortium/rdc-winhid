# SPDX-License-Identifier: GPL-2.0-or-later
"""Check both PE entry routes without running Setup."""
import argparse
import importlib.util
from pathlib import Path
import struct
import subprocess
import sys
from tempfile import TemporaryDirectory


def check_entries(output, families, check):
    failures = []
    for family in families:
        for name, subsystem in (("SETUP.EXE", 2), ("RDCHCMD.EXE", 3)):
            image = Path(output) / family / name
            if not image.is_file():
                failures.append(f"Missing {family}/{name}")
                continue
            data = image.read_bytes()
            opt = struct.unpack_from("<I", data, 0x3c)[0] + 24
            major, minor = struct.unpack_from("<HH", data, opt + 48)
            route = struct.unpack_from("<H", data, opt + 68)[0]
            if (major, minor, route) != (3, 10, subsystem):
                failures.append(f"Wrong subsystem: {family}/{name}")
            check(image)
    if failures:
        raise AssertionError("\n".join(failures))


def check_probe_link(build, output, directory):
    vc, _, env = build.compiler_environment()
    bin_dir = vc / "Bin"
    env["TEMP"] = env["TMP"] = env["TMPDIR"] = str(directory)

    # Link the fixture twice to check the compiler reference and its resolution.
    source = directory / "frame.c"
    source.write_text(
        "void probe_entry(void)\n"
        "{\n"
        "    volatile char frame[8192];\n"
        "    frame[0] = 1;\n"
        "    frame[sizeof(frame) - 1] = frame[0];\n"
        "}\n", encoding="ascii")
    build.invoke([bin_dir / "cl.exe", *build.COMPILE_OPTIONS, source], directory, env)
    link = [bin_dir / "link.exe", "/nologo", "/nodefaultlib", "/entry:probe_entry",
            "/subsystem:console,3.10", "/out:frame.exe", "frame.obj"]
    result = subprocess.run(link, cwd=directory, env=env,
                            creationflags=subprocess.CREATE_NO_WINDOW,
                            stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)
    if result.returncode == 0 or not any(
        "unresolved external symbol __chkstk" in line
        for line in result.stdout.splitlines()
    ):
        raise AssertionError("frame.obj did not require __chkstk: " + result.stdout)
    build.invoke([*link, output / "nt3-4" / "chkstk.obj"], directory, env)


class StackHeaderFixture:
    def __init__(self, image, offset, value):
        self.name = image.name
        data = image.read_bytes()
        opt = struct.unpack_from("<I", data, 0x3c)[0] + 24
        self.data = data[:opt + offset] + struct.pack("<I", value) + data[opt + offset + 4:]

    def read_bytes(self):
        return self.data


def check_stack_rejections(build, output):
    failures = []
    for name, _, subsystem in build.ENTRIES:
        image = output / "nt3-4" / name
        for offset, value in ((72, 2 * 1024 * 1024), (76, 8192)):
            try:
                build.check_imports(StackHeaderFixture(image, offset, value), subsystem)
            except ValueError as error:
                if "stack" not in str(error):
                    raise
            else:
                failures.append(f"{name} accepted stack header offset {offset} = {value}")
    return failures


def check_runtime_inventory(build, directory):
    policy = directory / "runtime-names.txt"
    policy.write_text("kernel32.dll MoveFileExA OS_NT35 fixture\n", encoding="ascii")
    source = directory / "fixture.c"
    source.write_text('real_resolve("kernel32.dll", "MoveFileExA", OS_NT35);\n',
                      encoding="ascii")
    build.check_runtime(directory)
    policy.write_text(policy.read_text(encoding="ascii") +
                      "kernel32.dll AttachConsole OS_OTHER fixture\n", encoding="ascii")
    source.write_text(source.read_text(encoding="ascii") +
                      '// real_resolve("kernel32.dll", "AttachConsole", OS_OTHER);\n',
                      encoding="ascii")
    try:
        build.check_runtime(directory)
    except ValueError as error:
        if "unused runtime name kernel32.dll!AttachConsole" not in str(error):
            raise
    else:
        return ["runtime check accepted stale kernel32.dll!AttachConsole"]
    return []


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("output", type=Path)
    args = parser.parse_args()
    setup = Path(__file__).resolve().parents[1]
    sys.dont_write_bytecode = True
    spec = importlib.util.spec_from_file_location("setup_build", setup / "build.py")
    build = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(build)
    manifest = build.load_script("setup_manifest", setup / "check_manifest.py")

    def check(image):
        build.check_imports(image)
        manifest.check_image(image)

    check_entries(args.output, build.FAMILIES, check)
    failures = check_stack_rejections(build, args.output)
    with TemporaryDirectory(dir=args.output) as temporary:
        failures.extend(check_runtime_inventory(build, Path(temporary)))
        check_probe_link(build, args.output.resolve(), Path(temporary))
    if failures:
        raise AssertionError("\n".join(failures))
    print("Setup entry PE, stack and runtime checks passed")


if __name__ == "__main__":
    main()
