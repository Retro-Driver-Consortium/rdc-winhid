# SPDX-License-Identifier: GPL-2.0-or-later
"""Generate the guest-only RDCTOUCH test INF under out/."""
import argparse
from datetime import datetime, timezone
from pathlib import Path
from shutil import copyfile
import sys

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parent / "include"))
import touch_ids  # noqa: E402  (record 0030 sections 3.2 to 3.4: the one id grammar)

OUT = HERE.parents[1] / "out"
IMAGES = OUT / "host" / "wdm"
LEGACY_SOURCE = "rdctch9x.sys"
HOSTED_95_INF = "rdctoucw.inf"
NATIVE_98_INF = "rdctch9x.inf"
TEST_9X_OPTION = "--test-9x-package"
TEST_9X_HELP = ("write the 9x guest-test package (the release package for Windows 98 and Me is always "
                "written)")
MODEL_MARKER = "; Hardware IDs come from src/include/touch-ids.txt."


def stamp(template):
    date = datetime.now(timezone.utc).strftime("%m/%d/%Y")
    return template.replace("@DRIVER_VER@", date + ",1.0.0.0")


def test_ids(text):
    """The test-only ids of an id list, &REV_ and &MI_ parts kept, without their tags."""
    return [entry.id for entry in touch_ids.parse(text) if entry.test]


# The INFs of the untried ids (tag "untried"), made from the ordinary ones: the same service and
# settings, other model lines and an own catalog. The build writes them beside their templates.
UNTRIED_INFS = {"rdctouch.inf": "rdctchu.inf", "rdctch9x.inf": "rdctch9u.inf"}


def untried_text(text, ids_text):
    """The template with the untried ids alone in every models section that has ids."""
    ids = sorted(touch_ids.subset(touch_ids.parse(ids_text), touch_ids.UNTRIED))
    lines, section, models = [], "", False
    for line in text.splitlines():
        if line.startswith("["):
            section, models = line, False
        if models and " = RDC" in line and "USB\\" in line:
            continue
        if line.startswith("CatalogFile"):
            line = "CatalogFile = rdctchu.cat"
        lines.append(line)
        if line == MODEL_MARKER:
            models = True
            install = "RDC7_Install" if section.endswith(".6.1.1]") else "RDC_Install"
            lines.extend("%%DeviceName%% = %s, %s" % (install, id_) for id_ in ids)
    return "\n".join(lines) + "\n"


def write_inf(output, test=False, *, legacy=False, template=None, ids_text=None, release=False,
              untried=False):
    template = template or ("rdctch9x.inf" if legacy else "rdctouch.inf")
    text = (HERE / template).read_text(encoding="ascii")
    if untried:
        if ids_text is None:
            ids_text = (HERE.parent / "include/touch-ids.txt").read_text(encoding="ascii")
        text = untried_text(text, ids_text)
    if test:
        if ids_text is None:
            ids_text = (HERE.parent / "include/touch-ids.txt").read_text(encoding="ascii")
        ids = test_ids(ids_text)
        lines = []
        section = ""
        for line in text.splitlines():
            if line.startswith("["):
                section = line
            lines.append(line)
            if line == MODEL_MARKER:
                install = "RDC7_Install" if section.endswith(".6.1.1]") else "RDC_Install"
                lines.extend("%%DeviceName%% = %s, %s" % (install, id_) for id_ in ids)
                lines.append("%DeviceName% = RDC_Control, HID_DEVICE_UP:FF54_U:0057")
        # The guest collection has no function driver on either family.
        lines.extend(("", "[RDC_Control]"))
        if not legacy:
            lines.extend(("", "[RDC_Control.NT]", "", "[RDC_Control.NT.Services]",
                          "AddService = , 0x00000002"))
        text = "\n".join(lines) + "\n"
    if release:
        # The release folder ships the image under its installed name.
        text = text.replace("rdctouch.sys,%s\n" % LEGACY_SOURCE, "rdctouch.sys\n")
        text = text.replace("%s = 1\n" % LEGACY_SOURCE, "rdctouch.sys = 1\n")
        if LEGACY_SOURCE in text:
            raise ValueError("%s still names %s" % (template, LEGACY_SOURCE))
    output.parent.mkdir(parents=True, exist_ok=True)
    output.write_bytes(stamp(text).replace("\n", "\r\n").encode("ascii"))


def write_package(inf, images, sources, *, legacy=False, test=False, template=None, release=False):
    folder = inf.parent
    if folder.exists() and any(folder.iterdir()):
        raise FileExistsError("package destination is not empty: %s" % folder)
    for relative in sources.values():
        source = images / relative
        if not source.is_file():
            raise FileNotFoundError("build the RDCTOUCH package first: %s is missing" % source)
    # Publish the INF last so an interrupted copy cannot advertise a partial package.
    for name, relative in sources.items():
        dest = folder / name
        dest.parent.mkdir(parents=True, exist_ok=True)
        copyfile(images / relative, dest)
    write_inf(inf, test=test, legacy=legacy, template=template, release=release)


def write_test_package(inf, images, *, legacy=False):
    if legacy:
        package = images / "package/9x"
        shipped = package / "rdctch9x.inf"
        names = (LEGACY_SOURCE,)
    else:
        package = images / "package/nt"
        shipped = package / "rdctouch.inf"
        names = ("rdctouch.sys", "AMD64/rdctouch.sys")
    if not shipped.is_file():
        build_hint = " with " + TEST_9X_OPTION if legacy else ""
        raise FileNotFoundError("build the RDCTOUCH package first%s: %s is missing" %
                                (build_hint, shipped))
    write_package(inf, package, {name: name for name in names}, legacy=legacy, test=True)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("output_dir", type=Path, nargs="?")
    parser.add_argument("--images", type=Path, default=IMAGES)
    parser.add_argument(TEST_9X_OPTION, action="store_true", help=TEST_9X_HELP)
    args = parser.parse_args()
    if args.test_9x_package:
        default, name = IMAGES / "test-9x", "rdctch9x.inf"
    else:
        default, name = IMAGES / "test-nt", "RDCTOUCH-TEST.INF"
    output = (args.output_dir or default).resolve() / name
    if OUT.resolve() not in output.parents:
        parser.error("test INF must be generated under out/")
    try:
        write_test_package(output, args.images, legacy=args.test_9x_package)
    except OSError as error:
        parser.exit(1, "%s\n" % error)
    print(output)


if __name__ == "__main__":
    main()
