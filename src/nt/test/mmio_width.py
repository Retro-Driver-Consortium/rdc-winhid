# SPDX-License-Identifier: GPL-2.0-only
"""Check legacy NT assembly listings for narrowed volatile register reads."""

import re
import subprocess
from pathlib import Path
from tempfile import TemporaryDirectory

import build as nt_build


NAME = "Legacy NT MMIO width"

SOURCE = re.compile(r"^; (\d+)\s*:\s?(.*)$")
PROCEDURE = re.compile(r"^(\S+)\s+(PROC|ENDP)\b")
NARROW = re.compile(r"\b(BYTE|WORD)\s+PTR\s+([^,;]+)", re.I)
STACK = re.compile(r"\b(?:esp|ebp)\b", re.I)


def volatile_pointer(types):
    return re.compile(r"\b(?=[\w\s]*\bvolatile\b[\w\s]*\*)"
                      r"(?:(?:const|volatile)\s+)*(?:" + types + r")"
                      r"(?:\s+(?:const|volatile))*\s*\*")


VOL32 = volatile_pointer(
    r"RDCU_U32|ULONG|LONG|u32|s32|DWORD|UINT32|INT32|uint32_t|int32_t|"
    r"(?:(?:un)?signed\s+)?(?:long(?:\s+int)?|int)|unsigned|signed")
ATOMIC_SWAP_CAST = re.compile(r"\bNtAtomicSwap\(\s*\(LONG\s+volatile\s*\*\s*\)")
VOL16 = volatile_pointer(
    r"RDCU_U16|USHORT|SHORT|u16|s16|WORD|UINT16|INT16|uint16_t|int16_t|"
    r"(?:(?:un)?signed\s+)?short(?:\s+int)?")


def listing_hits(listing):
    function = None
    source = []
    after_instruction = False
    for line in listing:
        marker = SOURCE.match(line)
        if marker:
            if after_instruction:
                source.clear()
            source.append(marker.groups())
            after_instruction = False
            continue
        procedure = PROCEDURE.match(line)
        if procedure:
            symbol, directive = procedure.groups()
            function = re.sub(r"^_|@\d+$", "", symbol) if directive == "PROC" else None
            if function is None:
                source.clear()
        if function and source and line.startswith("\t"):
            after_instruction = True
            operands = [width.upper() for width, address in NARROW.findall(line.split(";", 1)[0])
                        if not STACK.search(address)]
            if operands:
                expanded = " ".join(code.strip() for _, code in source)
                # Passing a pointer to the out-of-line atomic swap performs
                # no volatile access at the call site. The listing can group
                # the following IRP byte flag update under that source line.
                accesses = ATOMIC_SWAP_CAST.sub("NtAtomicSwap(", expanded)
                if VOL32.search(accesses) or ("BYTE" in operands and VOL16.search(accesses)):
                    lines = source[0][0]
                    if len(source) > 1:
                        lines += "-" + source[-1][0]
                    yield "%s preprocessed line %s: %s\n    %s" % (
                        function, lines, line.strip(), expanded)


def compile_error(phase, result):
    output = (result.stderr + result.stdout).splitlines()
    errors = [line for line in output if "error" in line.lower()]
    return "%s failed (exit %d): %s" % (phase, result.returncode, "\n".join(errors or output[-3:]))


def scan_source(paths, source, directory, flags):
    env = nt_build.env()
    pp_flags = [flag for flag in flags if flag != "/c"]
    pp_flags += [nt_build.input_header(paths), *nt_build.include_flags(paths, directory)]
    result = subprocess.run([nt_build.cl, "/EP", *pp_flags, source],
                            cwd=directory, env=env, capture_output=True, text=True)
    if result.returncode:
        return [compile_error("preprocessing", result)]

    # MSVC 6.0 stops emitting source markers past approximately line 32767.
    lines = [line for line in result.stdout.splitlines() if line.strip()]
    if not lines or len(lines) > 32767:
        return ["cannot reliably list %d preprocessed lines" % len(lines)]
    preprocessed = Path(directory, "scan.c")
    preprocessed.write_text("\n".join(lines) + "\n")
    assembly = preprocessed.with_suffix(".asm")
    assembly.unlink(missing_ok=True)
    # The scan source already includes the forced headers and expanded macros.
    cc_flags = [flag for flag in flags if not flag.startswith(("-D", "/D", "-FI", "/FI"))]
    result = subprocess.run([nt_build.cl, *cc_flags, "/Zd", "/FAs", preprocessed.name],
                            cwd=directory, env=env, capture_output=True, text=True)
    if result.returncode:
        return [compile_error("assembly compile", result)]
    with assembly.open(errors="replace") as listing:
        return list(listing_hits(listing))


def check(paths, output_dir):
    if not Path(nt_build.cl).is_file():
        return False, "MSVC 6.0 compiler missing at " + nt_build.cl

    # Feature defines and the generated header can change the register
    # accesses that are compiled into each image.
    scanned = 0
    problems = []
    with TemporaryDirectory(prefix="mmio-width-", dir=output_dir) as directory:
        for image in nt_build.IMAGES:
            nt_build.write_version_header(image, directory)
            for folder, name in nt_build.image_sources(image):
                source = nt_build.source_path(paths, folder, name)
                scanned += 1
                flags = nt_build.compile_flags(name, image)
                try:
                    hits = scan_source(paths, source, directory, flags)
                except OSError as error:
                    hits = [str(error)]
                if source.is_relative_to(nt_build.ROOT):
                    path = source.relative_to(nt_build.ROOT).as_posix()
                else:
                    path = "platform/" + source.relative_to(paths.directory).as_posix()
                problems.extend("%s (%s): %s" % (path, image.name, hit) for hit in hits)

    summary = "%d legacy compilation units across %d images" % (scanned, len(nt_build.IMAGES))
    if problems:
        return False, summary + "\n  " + "\n  ".join(problems)
    return scanned > 0, summary
