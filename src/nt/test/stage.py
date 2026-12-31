# stage.py - make the test layout, checking hashes before writing any files.
#   python stage.py [snapshot-dir] [-PlatformDir checkout]
import argparse
import hashlib
from pathlib import Path
import shutil
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[3] / "src/nt"))
from platform_paths import ROOT, checked_platform, platform_argument

LAYOUT = Path(__file__).with_name("layout.txt")
STAGE = ROOT / "out/host/nt/stage"
LOCAL_SOURCES = {
    "src/nt/rdcrefuse.h",
    "src/nt/rdcrefuse.c",
    "src/core/diag/rdchdiag.c",
    "src/core/diag/hidlog.c",
    "src/include/rdchdiag.h",
    "src/core/status/rdchstat.c",
    "src/core/status/rdchstat.h",
    "src/core/hid/hidlive.h", "src/core/touch/core/twlive.h", "src/core/status/test/livestub.h",
    "src/nt/test/tser.py",
    "src/nt/img_tser.c",
    "src/nt/rdctser.h",
    "src/nt/twntser.c",
    "src/nt/tserhost.h",
    "src/core/touch/core/twser.c",
    "src/nt/test/ttser.c",
    "src/nt/test/tserstub.h",
    "src/core/hid/hidwalk.c", "src/core/hid/hidwalk.h",
    "src/core/hid/hidkeyboard.c", "src/core/hid/hidkeyboard.h",
    "src/core/ps2/synaptics.c",
    "src/core/ps2/elan.c",
    "src/core/ps2/elan-stick.h",
    "src/core/ps2/alps.c",
    "src/core/ps2/alps_v3.c",
    "src/core/ps2/alps_v7.c",
    "src/core/ps2/alps_v1.c",
    "src/core/ps2/alps_v4.c",
    "src/core/ps2/alps_v6.c",
    "src/core/ps2/alps_v8.c",
    "src/core/ps2/synold.c",
    "src/core/ps2/elan_v1.c",
    "src/core/ps2/focaltech.c",
    "src/core/ps2/cypress.c",
    "src/core/ps2/sentelic.c",
    "src/core/ps2/lifebook.c",
    "src/core/ps2/byd.c",
    "src/core/ps2/vmmouse.c",
    "src/core/ps2/ps2opt.c",
    "src/core/ps2/ps2priv.h",
    "src/core/ps2/ntwireclock.h",
    "src/core/ps2/mouse.c", "src/core/ps2/mouse.h",
    "src/core/ps2/tpoint.c", "src/core/ps2/tpoint.h",
    "src/core/ps2/tpguest.c", "src/core/ps2/tpguest.h", "src/core/ps2/stickscroll.h",
    "src/core/smbus/rmif03.c", "src/core/smbus/rmif03.h",

    "src/core/touch/host/touchhost.c", "src/core/touch/host/touchhost.h",
    "src/core/touch/core/twhid.c", "src/core/touch/core/twgest.c",
    "src/core/touch/core/twcfg.c", "src/core/touch/core/twcore.h",
    "src/core/touch/core/twproto.h", "src/include/touch.h",
    "src/core/calib/calib.c",
    "src/core/calib/calib.h",
    "src/core/calib/calibint.h",
    "src/core/store/inifmt.c",
    "src/core/store/inifmt.h",
    "src/core/store/rdchcrc.c",
    "src/core/store/rdchcrc.h",
    "src/core/store/rdchword.h",
    "src/nt/padids.c", "src/nt/padids.h", "src/nt/test/twdmsmbids.inc",
    "src/core/i2chid/quirks/i2cquirk.c",
    "src/core/touch/elants/telan.c",
    "src/core/touch/elants/telan.h",
    "src/core/i2chid/nt/test/ti2cquirk.c",
    "src/core/i2chid/nt/test/ti2cquirk-plain.inc",
    "src/core/i2chid/quirks/i2cquirk.h",
    "src/core/i2chid/quirks/i2cseq.h",
}


def read(path):
    try:
        return path.read_bytes().replace(b"\r\n", b"\n")
    except OSError as error:
        sys.exit("cannot read %s: %s" % (path, error))


def stage_files(paths, snapshot=None, *, stage=STAGE):
    files = {}
    failures = 0
    for number, line in enumerate(LAYOUT.read_text(encoding="ascii").splitlines(), 1):
        fields = line.partition("#")[0].split()
        if not fields:
            continue
        if len(fields) not in (3, 4) or (len(fields) == 4 and
                                         not fields[3].startswith("pinned-sha256=")):
            sys.exit("layout.txt:%d: expected <repo path> <winusb path> <sha>" % number)
        repo_path, win_path, original = fields[:3]
        expected = fields[3].split("=", 1)[1] if len(fields) == 4 else original
        destination = (stage / win_path).resolve()
        if not destination.is_relative_to(stage):
            sys.exit("layout.txt:%d: destination escapes the stage: %s" % (number, win_path))
        if destination in files:
            sys.exit("layout.txt:%d: duplicate destination %s" % (number, win_path))
        try:
            data = read(ROOT / repo_path if repo_path in LOCAL_SOURCES else paths.layout_file(repo_path))
        except ValueError as error:
            sys.exit(str(error))
        actual = hashlib.sha256(data).hexdigest()
        if actual != expected:
            print("FAIL hash %s (layout.txt says %s, the file is %s)" %
                  (repo_path, expected, actual))
            failures += 1
        if snapshot and "#" not in line:
            actual = hashlib.sha256(read(snapshot / win_path)).hexdigest()
            if actual != original:
                print("FAIL snapshot %s (layout.txt says %s, the snapshot is %s)" %
                      (win_path, original, actual))
                failures += 1
        files[destination] = data

    if failures:
        sys.exit("%d hash check(s) failed" % failures)

    # A dropped input must not be found in a previous test layout.
    if stage.resolve() != stage:
        sys.exit("redirected test stage: " + str(stage))
    if stage.is_dir():
        shutil.rmtree(stage)
    for destination, data in files.items():
        destination.parent.mkdir(parents=True, exist_ok=True)
        destination.write_bytes(data.replace(b"\n", b"\r\n"))
    print("staged %d files under %s" % (len(files), stage))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("snapshot", nargs="?", type=Path)
    platform_argument(parser)
    args = parser.parse_args()
    stage_files(checked_platform(args.platform_dir), args.snapshot)


if __name__ == "__main__":
    main()
