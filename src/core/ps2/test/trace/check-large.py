# SPDX-License-Identifier: GPL-2.0-or-later
"""Compile and link the common PS/2 objects with 16-bit Open Watcom."""
import argparse
import os
from pathlib import Path
import subprocess
import tempfile


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("output", type=Path, help="writable compiler output directory")
    parser.add_argument("--watcom", type=Path, default=os.environ.get("WATCOM"), required="WATCOM" not in os.environ)
    args = parser.parse_args()

    ps2 = Path(__file__).resolve().parents[2]
    include = ps2.parents[1] / "include"
    kit = args.watcom.resolve()
    compiler = next(p for p in (kit / "binnt64/wcc.exe", kit / "binnt/wcc.exe") if p.is_file())
    tools = compiler.parent
    args.output.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(prefix="ps2-large-", dir=args.output.resolve()) as tmp:
        env = dict(os.environ, WATCOM=str(kit), INCLUDE=str(kit / "h"),
                   PATH=str(tools) + os.pathsep + os.environ["PATH"], TMP=tmp, TEMP=tmp)
        sources = ("ps2", "mouse", "synaptics", "elan", "alps", "alps_v3", "alps_v7", "tpoint",
                   "alps_v1", "alps_v4", "alps_v6", "alps_v8", "synold", "elan_v1", "focaltech", "cypress", "sentelic", "lifebook", "byd", "vmmouse", "ps2opt", "test/tlarge")
        objects = []
        for source in sources:
            obj = Path(source).name + ".obj"
            subprocess.run([str(compiler), "-q", "-ml", "-za", "-bt=dos", "-dPS2_DOS9X",
                            "-dPS2_FAM_ALPS_V1=1", "-dPS2_FAM_ALPS_V3_V5=1", "-dPS2_FAM_ALPS_V4=1",
                            "-dPS2_FAM_ALPS_V6=1", "-dPS2_FAM_ALPS_V7=1", "-dPS2_FAM_ALPS_V8=1",
                            "-dPS2_FAM_SYN_OLD=1", "-dPS2_FAM_ELAN_V1=1",
                            "-dPS2_FAM_FOCALTECH=1", "-dPS2_FAM_CYPRESS=1", "-dPS2_FAM_SENTELIC=1",
                            "-dPS2_FAM_LIFEBOOK=1", "-dPS2_FAM_BYD=1", "-dPS2_FAM_VMMOUSE=1",
                            "-i=" + str(ps2 / "test/large"), "-i=" + str(ps2), "-i=" + str(include), "-fo=" + obj, str(ps2 / (source + ".c"))],
                           cwd=tmp, env=env, check=True)
            objects.append(obj)
        response = Path(tmp) / "link.lnk"
        response.write_text("system dos\noption quiet\nname ps2-large.exe\nfile " + ",".join(objects) + "\n",
                            encoding="ascii")
        subprocess.run([str(tools / "wlink.exe"), "@link.lnk"], cwd=tmp, env=env, check=True)
        if not (Path(tmp) / "ps2-large.exe").is_file():
            raise RuntimeError("Open Watcom did not produce the large-model image")
    print("Q63: common PS/2 objects compile and link with wcc -ml")


if __name__ == "__main__":
    main()
