# SPDX-License-Identifier: GPL-2.0-or-later
"""Build the serial lifecycle and Win32 comm fixtures and check altered copies."""
import argparse
import os
from pathlib import Path
import subprocess
import sys
from tempfile import TemporaryDirectory

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / 'test'))
import guard    # noqa: E402  keeps the program away from this PC


HERE = Path(__file__).resolve().parent
MON = HERE.parent
WIN32 = MON.parent
SRC = WIN32.parent
CORE = SRC / "core"

ALTERATIONS = (
    ("open failure", "p->handle = NULL;\n        ser_touch_close(p);", "p->handle = NULL;"),
    ("setup failure", "!SetCommTimeouts(p->handle, &timeouts)", "0 * SetCommTimeouts(p->handle, &timeouts)"),
    ("byte stream", "return *pending;", "return 1;"),
    ("quiet lift over a completed read", "*n = (DWORD)reading->InternalHigh;", "*n = 0;"),
    ("quiet lift over the driver's queue", "*empty = !*n && !stats.cbInQue;", "*empty = !*n;"),
    ("retry expiry", "retry->waited >= retry->limit", "retry->waited > retry->limit"),
    ("pointer sink", "return MOUSEEVENTF_VIRTUALDESK;", "return 0;"),
    ("key sink", "flags | KEYEVENTF_SCANCODE", "flags"),
)


def run(watcom, temp_root):
    bin_dir = watcom / "binnt64"
    if not (bin_dir / "wcl386.exe").is_file():
        bin_dir = watcom / "binnt"
    env = dict(os.environ, WATCOM=str(watcom))
    env["PATH"] = os.pathsep.join((str(bin_dir), env["PATH"]))
    env["INCLUDE"] = os.pathsep.join(str(watcom / name) for name in ("h", "h/nt"))
    includes = (WIN32, SRC / "include", CORE / "diag", CORE / "status",
                CORE / "touch/core", CORE / "calib", CORE / "store")
    sources = (
        HERE / "tmonwin.c", MON / "monpipe.c", MON / "serialwire.c", MON / "monstream.c",
        *(CORE / name for name in (
            "diag/rdchdiag.c", "status/rdchstat.c", "status/rdchlive.c", "calib/calib.c", "calib/calibcap.c",
            "store/inifmt.c", "store/rdchcrc.c", "store/rdchbind.c",
            "touch/core/twser.c", "touch/core/twcfg.c", "touch/core/twgest.c")),
    )
    actual = (WIN32 / "sertouch.c").read_text(encoding="ascii")
    monitor = (MON / "monserial.c").read_text(encoding="ascii")
    monitor_alterations = (
        ("pending buffer", "    if (pending) return 1;\n", ""),
        ("first touch waits for a lift", "int known_up = !decoder.down && !held_over;",
         "int known_up = seen && !decoder.down;"),
        ("finger forgotten at a capture's end",
         "    held_over |= decoder.down && !tw_ser_quiet_lift(decoder.proto);\n", ""),
        ("silent controller remembered", " && !tw_ser_quiet_lift(decoder.proto);", ";"),
        ("finger forgotten at a line error", "    held_over |= decoder.down;\n    tw_ser_init", "    tw_ser_init"),
        ("finger remembered across a reopen", "    held_over = 0;\n    mon_zero", "    mon_zero"),
        ("quiet lift taken as a discontinuity",
         "    int lifts = !temporary && tw_ser_quiet_lift(decoder.proto);",
         "    int lifts = 0;"),
        ("quiet lift ahead of the waiting bytes", "if (!lifts || (n && !pending) ||", "if (!lifts ||"),
        ("quiet lift counted from the last frame",
         "|| now - last_byte < SERIAL_IDLE_MS) {", "|| now - last_frame < SERIAL_IDLE_MS) {"),
        ("quiet lift at the first look", "                 now - quiet_from >= SERIAL_SETTLE_MS && armed", "                 armed"),
        ("quiet lift after a stall", "!quiet || now - quiet_poll >= SERIAL_STALL_MS", "!quiet"),
        ("quiet lift with a read outstanding", "purge, look ? &settle : NULL, &n,", "purge, NULL, &n,"),
        ("quiet lift over a stall in the poll", "GetTickCount() - looked + (now - quiet_poll)", "0 * looked + (now - quiet_poll)"),
        ("quiet lift over a gap and a stall", "GetTickCount() - looked + (now - quiet_poll)", "GetTickCount() - looked"),
        ("quiet lift never read again", " || (look && !settle)", ""),
        ("auto forgets the stored controller",
         "if (!temporary && protocol == preferred) {", "if (!temporary && !protocol) {"),
        ("auto swallows nothing", "        up = saw && !down;", "        up = 1;"),
        ("auto keeps a lost controller", "++bad_packets >= SERIAL_BAD_LIMIT", "++bad_packets >= 100000"),
        ("auto counts bad packets apart from good ones",
         "if (decoded > 0) bad_packets = 0;", "if (decoded > 100) bad_packets = 0;"),
        ("auto purges its window", "decoder.proto != TW_SER_AUTO && decoder.n &&", "decoder.n &&"),
        ("auto loads no fit", "start_route(have ? &record : NULL);", "start_route(NULL);"),
        ("auto check not completed", "mon_stream_detected(&check, detected_at);", "(void)0;"),
        ("auto check not taking the port", "port && !temporary && mon_stream_running(&check)) close_port();",
         "port && !temporary && !mon_stream_running(&check)) close_port();"),
        ("auto check counts earlier bytes",
         "    if (automatic && !temporary && mon_stream_running(&check)) return 1;\n", ""),
        ("auto check replaces a fit", "        if (verified()) return RDCH_CAP_REFUSED;\n", ""),
        ("live data for anybody", "    if (!allowed_now) return", "    if (allowed_now > 1) return"),
        ("live data asked for by anybody", "    if (capacity < RDCH_LV_HEADER_SIZE) return 0;\n    if (!allowed_now)",
         "    rdch_live_ask(&rdch_live, now, request_epoch);\n    if (!allowed_now)"),
        ("live data under a calibration", "    if (st->state & RDCH_ST_S_CALIBRATING) {\n        row.flags", "    if (st->state & 0x8000UL) {\n        row.flags"),
        ("live touches not counted", "        tw_live_frame(&live_touch, f, GetTickCount());",
         "        if (rdch_live.on > 1) tw_live_frame(&live_touch, f, GetTickCount());"),
        ("live buttons not counted", "    if (RDCH_LIVE_ON(&rdch_live))\n        rdch_live_pointer", "    if (rdch_live.on > 1)\n        rdch_live_pointer"),
        ("provisional reopen", "                connection = candidate_port;",
         "                if (!test) mon_zero(&retry_port, sizeof retry_port);\n"
         "                connection = candidate_port;"),
    )
    with TemporaryDirectory(dir=temp_root, prefix="serial-") as temp:
        directory = Path(temp)
        stand_ins = guard.build(watcom, directory)
        env["TMP"] = env["TEMP"] = temp
        exe = directory / "tmonwin.exe"
        cases = (("current", "", "", False),
                 *((label, before, after, False) for label, before, after in ALTERATIONS),
                 *((label, before, after, True) for label, before, after in monitor_alterations))
        for label, before, after, change_monitor in cases:
            original = monitor if change_monitor else actual
            if before and original.count(before) != 1:
                raise ValueError(f"{label}: expected one alteration site")
            source = original.replace(before, after, 1) if before else original
            (directory / "sertouch-under-test.inc").write_text(
                actual if change_monitor else source, encoding="ascii")
            (directory / "monserial-under-test.inc").write_text(
                source if change_monitor else monitor, encoding="ascii")
            subprocess.run(
                [bin_dir / "wcl386.exe", "-q", "-bt=nt", "-ze", "-wx", "-we", "-fe=" + str(exe),
                 *("-i=" + str(path) for path in (directory, MON, *includes)), *sources,
                 stand_ins, "advapi32.lib", "user32.lib"],
                cwd=directory, env=env, check=True)
            guard.check(exe)
            result = subprocess.run([exe], cwd=directory, env=env, capture_output=True, text=True)
            if not before:
                print(result.stdout, end="")
                if result.returncode:
                    raise RuntimeError(result.stdout + result.stderr or f"fixture exited {result.returncode}")
            elif result.returncode == 0 or "tsertouch.inc" not in (result.stdout + result.stderr):
                raise RuntimeError(f"{label}: expected a serial fixture assertion\n"
                                   f"{result.stdout}{result.stderr}")
            else:
                print(f"PASS rejected altered {label} (exit {result.returncode})")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--watcom", type=Path, required=True)
    parser.add_argument("--temp-root", type=Path, required=True)
    args = parser.parse_args()
    run(args.watcom.resolve(), args.temp_root.resolve())
