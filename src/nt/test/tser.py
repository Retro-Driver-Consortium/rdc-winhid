# SPDX-License-Identifier: GPL-2.0-or-later
"""Run the legacy serial touch fixture and altered copies."""
import argparse
from pathlib import Path
import shutil
import subprocess
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
import build
from platform_paths import checked_platform, platform_argument

MUTATIONS = (
    ("timeouts", "twntser.c", "timeouts.ReadTotalTimeoutConstant = 50;", "timeouts.ReadTotalTimeoutConstant = 51;"),
    ("no join", "twntser.c", "return JoinThread(&Reader, &wait);", "return TRUE;"),
    ("no rundown close", "twntser.c", "if (CloseFile != NULL) ZwClose(CloseFile);", "(void)CloseFile;"),
    ("no read recovery", "twntser.c", "if (!IsLineError(status)) break;",
     "if (!IsLineError(status) || status == STATUS_DEVICE_DATA_ERROR) break;"),
    ("no repeated-error delay", "twntser.c",
     "if (recoveredErrors == 2 && Stopping(50)) break;", ""),
    ("retain framing over line error", "twntser.c",
     "                Serial.n = 0;\r\n                broken = TRUE;\r\n                /* Query",
     "                broken = TRUE;\r\n                /* Query"),
    ("retain framing over idle gap", "twntser.c",
     "if (Serial.n && now - lastByte >= SERIAL_IDLE_MS) {",
     "if (lastByte && 0) {"),
    ("no reset", "twntser.c", "TouchHostReset(Engine);", ""),
    ("no tick", "twntser.c", "TouchHostTick(Engine, now);", ""),
    ("no pointer output", "img_tser.c", "OsMouseInput(&mouse);", ""),
    ("no open refusal", "twntser.c",
     "if (!Stopping(0)) RdcSerialRefused(status, OsTimeMs() - began);", "(void)began;"),
    ("no setup refusal", "twntser.c",
     "        RdcSerialRefused(status, OsTimeMs() - opened);", "        (void)opened;"),
    ("no read refusal", "twntser.c",
     "if (configured) RdcSerialRefused(status, OsTimeMs() - opened);", ""),
    ("refuse an idle stream", "twntser.c", "            NtInputService();",
     "            if (!recognized && Port->Protocol == TW_SER_AUTO && now - opened == 10000)"
     " RdcSerialRefused(STATUS_IO_TIMEOUT, now - opened);\r\n            NtInputService();"),
    ("head only", "img_tser.c", "rdch_ring_append(&Ring, Line, n);", ""),
    ("no clear on recognition", "img_tser.c",
     "if (rdch_record_started(&Refusals, &Once, &id, DriverVersion(), OsTimeMs()))",
     "if (rdch_record_started(&Refusals, &Once, &id, DriverVersion(), OsTimeMs()) && 0)"),
    ("no live level", "img_tser.c",
     "else RdcSetLevel(Head.level);", "else rdch_log_set_level(&Head, 1);"),
    ("wrong evidence", "img_tser.c", "entry.function = RDCH_FN_SERIAL_TOUCH;", "entry.function = 0;"),
    ("no contact reply", "img_tser.c", "touch->flags |= TWI_SERIAL;", ""),
    ("no key output", "img_tser.c", "OsKbdInput(&key, 1);", ""),
    # Calibration (record 0013, sections 5.4 and 7.4).
    ("no calibration gate", "img_tser.c", "TouchHostSetGate(Engine, CalGate, NULL);", ""),
    ("fit not required", "img_tser.c", "start.Required = TRUE;", "start.Required = FALSE;"),
    ("fit not applied", "img_tser.c",
     "return (BOOLEAN)(TouchHostSetFit(Engine, Record) != 0);", "return Record || TRUE;"),
    ("detected touch delivered", "img_tser.c",
     "        HoldTouch = (BOOLEAN)(Protocol != Preferred);", ""),
    ("remembered touch held", "img_tser.c",
     "HoldTouch = (BOOLEAN)(Protocol != Preferred);", "HoldTouch = TRUE;"),
    ("hold outlasts silence", "img_tser.c",
     "if (HoldTouch && Now - LastPacket >= 250) HoldTouch = FALSE;", ""),
    ("no binding on detection", "img_tser.c", "        CalBind(Protocol);\r\n", ""),
    ("detection never dropped", "twntser.c",
     "++badRun >= SERIAL_LOST_ERRORS && RdcSerialLost()) {",
     "++badRun >= SERIAL_LOST_ERRORS && decoded > 0 && RdcSerialLost()) {"),
    ("detection dropped early", "twntser.c",
     "#define SERIAL_LOST_ERRORS 48", "#define SERIAL_LOST_ERRORS 47"),
    ("detection dropped in a capture", "img_tser.c",
     "if (Cal.Cap.lease.value || Cal.Cap.write.value) return FALSE;", ""),
    ("no discontinuity sample", "img_tser.c",
     "rdch_cap_sample(&Cal.Cap, 0, 0, RDCH_CAP_DISCONTINUITY);", ";"),
    ("check of a verified port", "img_tser.c", "StreamVerified() || CheckId ==", "CheckId =="),
    ("any baud verified", "img_tser.c",
     "return RDCH_CAP_INVALID;\r\n    mon_stream_forget", "(void)0;\r\n    mon_stream_forget"),
    ("busy port not told", "img_tser.c", "if (!PortOpen) CalCheckNoPort();", ""),
    ("no frames to the check", "img_tser.c", "mon_stream_frame(&Check, Decoded, Now);", ""),
    ("auto not offered", "img_tser.c",
     "row.caps |= RDCH_ST_CAP_CAPTURE | RDCH_ST_CAP_SAVE |\r\n                        RDCH_ST_CAP_CAPTURE_READY;",
     "row.caps |= 0;"),
    ("result follows a new binding", "img_tser.c",
     "    if (!mon_stream_running(&Check)) mon_stream_forget(&Check);\r\n    NtCalStop", "    NtCalStop"),
    ("result replaced by another handle", "img_tser.c",
     "(Check.id && Check.owner != Owner))", "0)"),
    ("result outlives the port", "img_tser.c",
     "        mon_stream_forget(&Check);\r\n    if (Cal.Cap.lease.value)",
     "        (void)0;\r\n    if (Cal.Cap.lease.value)"),
    ("short stream reply", "img_tser.c",
     "if (Out < size) return STATUS_BUFFER_TOO_SMALL;\r\n    now", "now"),
    ("silent frame is a lift", "twntser.c", "RdcSerialSynthetic(missed);", ""),
    ("release keeps the port queue", "twntser.c",
     "IOCTL_SERIAL_PURGE, &purge,\r\n", "IOCTL_SERIAL_GET_COMMSTATUS, &purge,\r\n"),
    ("purge retried for ever", "twntser.c", "else if (++purgeFailed < 3)", "else if (++purgeFailed)"),
    ("check takes earlier packets", "img_tser.c", "            ++Releases;\r\n            if (!PortOpen)",
     "            if (!PortOpen)"),
    ("tick with the time before the load", "twntser.c",
     "RdcSerialTick(OsTimeMs());", "RdcSerialTick(now);"),
    ("hold timed from before the load", "img_tser.c", "LastPacket = OsTimeMs();\r\n    mon_stream", "LastPacket = Now;\r\n    mon_stream"),
    ("load counted as silence", "twntser.c", "last = OsTimeMs();", "last = now;"),
    ("release keeps the read", "twntser.c", "io.Information = 0;\r\n                Serial.n = 0;\r\n            }",
     "}"),
    ("closed handle keeps its check", "img_tser.c",
     "if (Check.owner == Owner) mon_stream_forget(&Check);", ""),
    ("capture on a dead port", "img_tser.c", "    return PortOpen;", "    return TRUE;"),
    ("error run forgotten", "twntser.c",
     "++badRun >= SERIAL_LOST_ERRORS && RdcSerialLost()) {",
     "++badRun >= SERIAL_LOST_ERRORS && (RdcSerialLost() || (badRun = 0))) {"),
    ("live touches not counted", "img_tser.c",
     "TouchHostSetSeen(Engine, Seen, NULL);", ""),
    ("live data in a capture", "img_tser.c",
     "    if (st.state & RDCH_ST_S_CALIBRATING) {\r\n        Rows->flags", "    if (!Max) {\r\n        Rows->flags"),
    ("live buttons not counted", "img_tser.c",
     "        if (RDCH_LIVE_ON(&rdch_live))\r\n            rdch_live_pointer", "        if (Event == NULL)\r\n            rdch_live_pointer"),
    ("live reload: another port not named", "img_tser.c",
     "if (!SameText(text, PortText))", "if (0)"),
    ("live reload: another device not named", "img_tser.c",
     "if (!SameText(path, PortPath))", "if (0)"),
    ("live reload: the touch stays held", "img_tser.c",
     "        TouchHostRelease(Engine);\r\n        (void)ReloadTouch();", "        (void)ReloadTouch();"),
    ("contacts read in a capture", "img_tser.c",
     "return STATUS_DEVICE_BUSY;\r\n    if (Code == RDCHCTL_TOUCH_810)", "(void)0;\r\n    if (Code == RDCHCTL_TOUCH_810)"),
)

def check_port_names(image):
    data = image.read_bytes()
    for kind in ("Pointer", "Keyboard"):
        for prefix in ("", "RdcTser"):
            name = f"\\Device\\{prefix}{kind}Port"
            present = (name + "\0").encode("utf-16le") in data
            if present != (prefix == ""):
                expected = "missing" if prefix == "" else "present"
                raise SystemExit(f"FAIL {image.name}: {name} is {expected}")
    for name in (r"\Device\RdcTser", r"\DosDevices\RDCTSER"):
        if (name + chr(0)).encode("utf-16le") not in data:
            raise SystemExit(f"FAIL {image.name}: {name} is missing")
    print(f"{image.name}: stock input port bases and serial control names verified", flush=True)


def stage_host(paths, destination):
    # Execute the pinned configuration, initialization and logging bodies with
    # the fixture's kernel calls. The rest of ntos.c serves unrelated hardware.
    host = paths.platform_file("src/host/nt/ntos.c").read_text(encoding="ascii")
    config_start = host.index("UNICODE_STRING NtRegistryPath")
    config_end = host.index("\n#endif", host.index("static void ReadConfig"))
    init = host[host.index("KEVENT NtWorkerEvent"):host.index("/* -----", host.index("void NtOsInit"))]
    log = host[host.index("#define LOG_RING"):host.index("\n#endif", host.index("void OsLogStr"))]
    destination.write_text(
        '#include "tserstub.h"\n#define GlobalLock HostGlobalLock\n'
        '#ifndef PREVIOUS_DEBUG_PORT\n#include "tserhost.h"\n#endif\n'
        "static ULONG TickCountLow(void) { return 0; }\n" +
        host[config_start:config_end] + init + log,
        encoding="ascii")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("output", type=Path)
    parser.add_argument("--image", type=Path,
                        default=Path(build.out_dir) / "rdctser.sys")
    parser.add_argument("--previous-reader", type=Path,
                        help="earlier twntser.c to compile against the blocked-read fixture")
    platform_argument(parser)
    args = parser.parse_args()
    check_port_names(args.image)
    output = args.output.resolve()
    output.mkdir(parents=True, exist_ok=True)
    tree = output / "src"
    for relative in ("nt/test/ttser.c", "nt/test/tserstub.h", "nt/img_tser.c",
                     "nt/rdctser.h", "nt/tserhost.h", "nt/twntser.c", "nt/rdcrefuse.c", "nt/rdcrefuse.h",
                     "nt/calnt.c", "nt/calnt.h", "nt/rdchctl_nt.h", "win32/rdchmon/monstream.c",
                     "win32/rdchmon/monstream.h", "win32/rdchmon/serialwire.h"):
        dest = tree / relative
        dest.parent.mkdir(parents=True, exist_ok=True)
        shutil.copyfile(build.ROOT / "src" / relative, dest)
    for folder in ("core/touch", "core/calib", "core/store", "core/diag", "core/status", "include"):
        shutil.copytree(build.ROOT / "src" / folder, tree / folder, dirs_exist_ok=True)
    reader = tree / "nt/twntser.c"
    # The calibration producer includes the kernel header by name.
    (tree / "nt/test/ntdrv.h").write_text('#include "tserstub.h"\n', encoding="ascii")
    originals = {name: (tree / "nt" / name).read_bytes() for name in ("twntser.c", "img_tser.c")}
    host = tree / "nt/test/tserhost.c"
    serial = next(image for image in build.IMAGES if image.function == "tser")
    assert "/FI" + str(build.ROOT / "src/nt/tserhost.h") in build.compile_flags("ntos.c", serial)
    stage_host(checked_platform(args.platform_dir), host)
    sources = [tree / "nt/test/ttser.c", host, reader,
               *(tree / folder.removeprefix("src/") / name
                 for folder, name in build.TOUCH_SOURCES),
               tree / "core/touch/core/twser.c", tree / "nt/rdcrefuse.c",
               tree / "nt/calnt.c", tree / "win32/rdchmon/monstream.c",
               tree / "core/calib/calibcap.c", tree / "core/calib/calibload.c",
               tree / "core/calib/calibfeed.c", tree / "core/store/rdchbind.c",
               tree / "core/diag/rdchdiag.c", tree / "core/diag/hidlog.c",
               tree / "core/status/rdchstat.c", tree / "core/status/rdchlive.c",
               tree / "core/status/rdchreload.c"]
    environment = build.env()
    environment["INCLUDE"] = str(Path(build.vc98) / "Include")
    environment["LIB"] = str(Path(build.vc98) / "Lib")
    exe = output / "ttser.exe"
    compile_args = [build.cl, "/nologo", "/TC", "/W3", "/WX", "/Gy", "/DRDCTSER_TEST",
            "/I" + str(tree / "nt/test"), "/I" + str(tree / "nt"), "/I" + str(tree / "include"),
            "/I" + str(tree / "core/calib"), "/I" + str(tree / "core/store"), "/I" + str(tree / "core/status"),
            "/I" + str(tree / "win32/rdchmon"), "/I" + str(tree / "core/touch/core"),
            "/I" + str(Path(build.ntddk) / "inc"), *sources,
            "/Fe" + str(exe), "/link", "/OPT:REF"]
    for label, target, old, new in (("baseline", None, None, None),
                                    ("previous DebugPort", None, None, None), *MUTATIONS):
        for name, original in originals.items():
            if name == target:
                assert original.count(old.encode("ascii")) == 1
                original = original.replace(old.encode("ascii"), new.encode("ascii"))
            (tree / "nt" / name).write_bytes(original)
        defines = ["/DPREVIOUS_DEBUG_PORT"] if label == "previous DebugPort" else []
        subprocess.run([*compile_args[:1], *defines, *compile_args[1:]],
                       cwd=output, env=environment, check=True)
        result = subprocess.run([exe], cwd=output, capture_output=True, text=True, timeout=30)
        print(f"{label}: exit {result.returncode} {result.stdout.strip()}", flush=True)
        if (label == "baseline" and result.returncode != 0) or (
                label != "baseline" and (result.returncode != 1 or "FAIL" not in result.stdout)):
            return 1
    if args.previous_reader:
        for name, original in originals.items():
            (tree / "nt" / name).write_bytes(original)
        previous = args.previous_reader.read_text(encoding="ascii")
        reader.write_text(previous.replace("void RdcSerialStop(void)", "static void PreviousStop(void)")
                          + "\nBOOLEAN RdcSerialStop(ULONG TimeoutMs)"
                            " { (void)TimeoutMs; PreviousStop(); return TRUE; }\n"
                            "void RdcSerialDrain(void) {}\n", encoding="ascii")
        subprocess.run(compile_args, cwd=output, env=environment, check=True)
        try:
            subprocess.run([exe, "previous-reader"], cwd=output,
                           capture_output=True, timeout=8, check=True)
        except subprocess.TimeoutExpired as error:
            if b"old reader reached shutdown with a pending read" not in (error.stdout or b""):
                raise
            print("previous reader: harness timeout (8 s) after entering shutdown", flush=True)
        else:
            print("FAIL previous reader unexpectedly completed shutdown", flush=True)
            return 1
    return 0

if __name__ == "__main__":
    sys.exit(main())
