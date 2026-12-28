# SPDX-License-Identifier: GPL-2.0-or-later
"""Build and run the function node, vendor panel, pass-through and Wacom tablet fixtures of
RDCTOUCH.SYS and their altered drivers."""
import os
from pathlib import Path
import subprocess
import sys
from tempfile import TemporaryDirectory

from calibhost import fixture_command, kit_path

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[2]
DRIVER = HERE.parent / "rdctouch.c"
OUT = Path(os.environ.get("RDCTOUCH_HOST_OUT", ROOT / "out/host/wdm"))
# For each fixture source: its cases, and its planted faults as (name, case, text, its
# replacement, the check that must fail, and the one build it is for if not both).
FIXTURES = (
    ("tfnodedrv", "FNODE_DRIVER_SOURCE", ("full", "cut", "whole", "missing", "association", "unread", "vendor", "quirk",
                                       "mode-0", "mode-1", "mode-2"), (
        ("owns-config", "full", "X->OwnsConfig = X->Mi == TB_MI_WHOLE && WholeDevice(X);",
         "X->OwnsConfig = TRUE;", "!extension.OwnsConfig && extension.Iface == 1"),
        ("early-class", "association", "    X->ProfileClass = id->bInterfaceClass;\n    FillProfileBlock(X);\n",
         "", "block[RDCH_SN_PROF_NODE_CLASS] == 3"),
        ("first-interface", "full", "p[2] == sel.ifc.number && p[3] == 0", "p[3] == 0",
         "info->InterfaceNumber == 1 && !info->AlternateSetting"),
        ("shared-mode", "mode-2",
         "        if (s->ModeOk || ++s->ModeTries > s->X->Program[0].retries) s->ModePhase = FALSE;\n",
         "", "extension.ModeSet == (stalls < 2)"),
        ("any-profile", "quirk", "if (!ProfileServed(X->Profile)) {", "if (0) {",
         "PnpStatus(&fdo, IRP_MN_START_DEVICE) == STATUS_DEVICE_CONFIGURATION_ERROR"),
    )),
    ("tpaneldrv", "PANEL_DRIVER_SOURCE",
     ("egalax", "mtouch", "e2i", "e2i-function", "gunze", "nexio", "nexio-power", "nexio-stuck", "overflow", "native",
      "start-failure", "function-whole", "unread-ids", "no-bulk"), (
        ("ack-overlap", "nexio", "if (!X->AcksOwed || X->AckIrp) return NULL;",
         "if (!X->AcksOwed) return NULL;",
         "!ack_irp && urb->UrbBulkOrInterruptTransfer.TransferBufferLength == 2"),
        ("ack-forgotten", "nexio", "    PumpAcks(X);\n    ReleaseRequest(X);\n",
         "    ReleaseRequest(X);\n", "acks == i && ack_irp"),
        ("stale-packet", "egalax", "            ResetPanel(X);\n", "", "touch.n == n"),
        ("lost-lift", "overflow", "if (p->State.lost != lost && !p->State.touch) {", "if (0) {",
         "touch.n == n"),
        ("ack-nesting", "nexio", "    if (!X->AckPump) {", "    if (1) {", "ack_deepest == 1"),
        ("ack-lost", "nexio", "    X->ResetRequested = TRUE;\n    KeSetEvent(&X->Work, 0, FALSE);\n}",
         "    KeSetEvent(&X->Work, 0, FALSE);\n}", "extension.ResetRequested"),
        ("ack-power", "nexio-power", "    if (irp || X->AcksOwed) AckMissed(X);\n", "",
         '!strcmp(requests, "R Ro") && bulk_out == i + 2'),
        ("ack-deadline", "nexio-stuck", "Uptime() - X->AckStarted >= ACK_TIMEOUT) {",
         "0) {", "extension.AckFailures == 1 && ack_cancels == 1"),
        ("ack-early", "nexio-stuck", "Uptime() - X->AckStarted >= ACK_TIMEOUT) {",
         "1) {", "ack_irp && !ack_cancels"),
        ("ack-time", "nexio-stuck", "#define ACK_TIMEOUT 20000000LL ", "#define ACK_TIMEOUT 10000000LL ",
         "ticks - before == 20000000UL / tick_increment"),
        ("ack-twice", "nexio-stuck", "!canceling && !X->AckExpired &&", "!canceling &&",
         "extension.AckFailures == 2 && !late_ack"),
        ("native-stuck", "native", "                ReleasePanel(X);\n", "",
         "packet.irp.IoStatus.Information == TB_PANEL_BYTES && report[1] == 0"),
        ("read-bound", "gunze", "(N > X->ReadLen && !X->Panel)", "N > X->ReadLen", "touch.n == n"),
        ("device-feature", "native", "    if (X->Panel) {\n        /* The descriptor is this",
         "    if (0) {\n        /* The descriptor is this",
         "a request a vendor panel does not take"),
    )),
    ("tgroupdrv", "GROUP_DRIVER_SOURCE",
     ("pair", "power", "no-parent", "two-parents", "three", "two-owners", "no-tag",
      "native"), (
        ("group-gate", "pair", "        if (!GroupFrame(X, &f)) goto drain;\n",
         "        (void)GroupFrame(X, &f);\n",
         "Taken(1, down, sizeof(down)) == FALSE"),
        ("group-lift", "pair", "            else GroupLift(X);\n", "", "released == 1"),
        ("group-early", "pair", "        if (!GroupFrame(X, &f)) goto drain;\n",
         "        if (!GroupFrame(X, &f)) goto drain;\n        if (!f.n) GroupRelease(X);\n",
         "a release of the pointer before the class has the last output"),
        ("group-unread", "pair", "if (!X->Releases && !X->ReportPending && X->Qh == X->Qt) {", "if (1) {",
         "a release of the pointer before the class has the last output"),
        ("group-click", "pair",
         "    if (!tw_engine_busy(&X->Eng) && !X->Eng.buttons) {\n        if (!X->Releases",
         "    if (1) {\n        if (!X->Releases",
         "a release of the pointer before the class has the last output"),
        ("group-wait", "pair", "if (NowMs() - X->GroupLiftMs >= GROUP_DELIVERY_MS) {", "if (0) {",
         "Abandoned(0)"),
        ("group-watch", "pair", "            return;\n        }\n    }\n    if (!X->TimerOn) ArmTimer(X);\n}\n",
         "            return;\n        }\n    }\n}\n", "Abandoned(0)"),
        ("group-expiry", "pair", "        X->GestureOwner = 0;\n        GroupLift(X);\n",
         "        X->GestureOwner = 0;\n", "Settled(0) && !dev[0].x.PenOwnerRepeats"),
        ("group-reset", "pair", "    }\n    GroupLift(X);\n}\n", "    }\n}\n",
         "dev[0].x.Group.joined && Settled(0)"),
        ("group-capture", "pair", "    if (release) GroupLift(X);\n", "",
         "dev[1].x.Group.joined && Settled(1)"),
        ("group-disabled", "pair", "    if (!X->Group.tag || !X->Enabled ||\n",
         "    if (!X->Group.tag ||\n", "!dev[1].x.Enabled && !dev[1].x.Group.owns"),
        ("group-stop", "pair", "    GroupLeave(X);\n    X->Group.tag = NULL;\n", "",
         "!dev[0].x.Group.partner && !g_GroupMembers->next"),
        ("group-suspend", "power", "            GroupLeave(X);\n", "", "!dev[1].x.Group.partner"),
        ("group-resume", "power",
         "        if (d0 && !X->InD0 && X->Started && !X->Stopping && !X->ReadGone) GroupJoin(X);\n",
         "", "dev[0].x.Group.partner == &dev[1].x.Group"),
        ("group-native", "native", "    if (X->Native) refused = ", "    if (0) refused = ",
         "!id_queries"),
        ("group-ask", "no-tag", "    if (!X->Profile || !X->Profile->group) return;\n",
         "    if (!X->Profile) return;\n", "!id_queries"),
    )),
    ("tpassdrv", "PASS_DRIVER_SOURCE", ("composite", "power", "mouse", "none", "refused", "memory"), (
        ("pass-input", "composite", "    if (PassInput(X, R, N)) goto drain;\n", "",
         "read.irp.IoStatus.Information == 8"),
        ("pass-short-read", "composite", "    if (Max >= *Bytes) tp_queue_pop(", "    tp_queue_pop(",
         "extension.Pass->Queue.count == 1"),
        ("pass-session", "composite", "    if (X->Pass->Epoch == epoch) return;\n", "    if (epoch) return;\n",
         "ReadIs(released, sizeof(released))"),
        ("pass-stale", "composite", "    PassSession(X);\n    return X->Pass && X->Pass->Queue.count;\n",
         "    return X->Pass && X->Pass->Queue.count;\n", "ReadIs(consumer_zero, sizeof(consumer_zero))"),
        # The legacy driver has one console session and no such timer.
        ("pass-quiet", "composite", "X->Pass->Queue.holding && ", "0 && ",
         "!memcmp(report, released, sizeof(released))", "native"),
        ("pass-recovery", "composite",
         "                if (!X->Native) ResetReports(X, FALSE);\n                PassReset(X);\n",
         "                if (!X->Native) ResetReports(X, FALSE);\n",
         "resets == 1 && ReadIs(released, sizeof(released))"),
        ("pass-power", "power", "            ResetReports(X, FALSE);\n            PassReset(X);\n",
         "            ResetReports(X, FALSE);\n", "extension.Pass->Queue.count == 1"),
        ("pass-device-id", "composite", "    report[0] = device;\n", "    report[0] = pk->reportId;\n",
         "sent_data[0] == 2 && sent_data[1] == 5"),
        ("pass-output", "composite",
         "    if (PassLength(X, input ? REPORT_INPUT : REPORT_OUTPUT, pk->reportId))\n", "    if (0)\n",
         "requests == 1"),
        ("pass-get-id", "composite", "            pk->reportBuffer[0] = pk->reportId;\n", "",
         "buffer[0] == 6 && buffer[1] == 0xA1"),
        ("pass-answer", "composite", "(transferred != (int)len || (Get && report[0] != device))",
         "transferred != (int)len", "== STATUS_DEVICE_DATA_ERROR"),
        ("pass-leak", "power", "    if (X->Pass) { ExFreePool(X->Pass); X->Pass = NULL; }\n", "",
         "!allocs"),
    )),
    ("twacdrv", "TABLET_DRIVER_SOURCE", ("graphire", "stuck", "halt", "stylus", "fingers", "no-touch"), (
        ("no-halt-lift", "halt", "    ReleasePanel(X);                    /* the queue went with the reset */\n", "",
         "packet.irp.IoStatus."),
        ("vendor-requests", "graphire", "if (s->X->Panel && !s->X->Panel->Model)",
         "if (s->X->Panel)", "writes == 1 && reads == 1"),
        ("no-release", "graphire",
         "        if (n) QueueNative(X, X->Panel->TwcLift, n, 0, ++X->NativeFrame[0], FALSE, TRUE);\n",
         "", "packet.irp.IoStatus."),
        ("no-mouse", "stuck", "                n = twc_mouse_report(&mouse, p->TwcReport);",
         "                n = 0;", "packet.irp.IoStatus."),
        ("mouse-held", "stuck", "        if (X->Panel->Twc.moused) {", "        if (0) {",
         "packet.irp.IoStatus."),
        ("long-read", "graphire", "p->RawSize = max(longest, twc_packet(&p->Twc));",
         "p->RawSize = TWC_RAW_MAX;", "extension.ReadLen == 16"),
        ("one-contact", "fingers", "X->Panel->Twc.is_touch ? X->Panel->Twc.ncontacts : 0;",
         "X->Panel->Twc.is_touch ? 1 : 0;", "extension.Maxc == 2"),
    )),
)


def main():
    # One fixture by name, and its cases alone, while its files are being changed.
    chosen = [arg for arg in sys.argv[1:] if arg != "--no-faults"]
    faults = "--no-faults" not in sys.argv[1:]
    wdk = kit_path()
    OUT.mkdir(parents=True, exist_ok=True)
    source = DRIVER.read_text(encoding="ascii")
    failed = False
    with TemporaryDirectory(prefix="tfnodedrv-", dir=OUT) as directory:
        work = Path(directory)
        env = os.environ.copy()
        for name in ("CL", "_CL_", "LINK", "_LINK_", "LIB"):
            env.pop(name, None)
        env.update(TEMP=directory, TMP=directory, TMPDIR=directory)

        def run(command):
            return subprocess.run([str(part) for part in command], cwd=work, env=env, text=True,
                                  capture_output=True)

        def build(fixture, name, native, extra=()):
            exe = work / (name + ".exe")
            command = [HERE / (fixture + ".c") if part == HERE / "trdclife.c" else part
                       for part in fixture_command(wdk, exe, native)]
            command[1:1] = extra
            result = run(command)
            print(f"{fixture} {name} build exit {result.returncode}", flush=True)
            if result.returncode:
                print(result.stdout + result.stderr, end="", flush=True)
                return None
            return exe

        for fixture, define, cases, mutations in FIXTURES:
            if chosen and fixture not in chosen:
                continue
            for native in (True, False):
                mode = "native" if native else "legacy"
                exe = build(fixture, mode, native)
                failed |= exe is None
                for case in cases if exe else ():
                    test = run([exe, case])
                    print(test.stdout + test.stderr, end="", flush=True)
                    print(f"{fixture} {mode} {case} fixture exit {test.returncode}", flush=True)
                    failed |= test.returncode != 0
                for name, case, original, new, assertion, *only in mutations if faults else ():
                    if only and only[0] != mode:
                        continue
                    if source.count(original) != 1:
                        print(f"FAIL {fixture} {name} expected one replacement", flush=True)
                        failed = True
                        continue
                    copy = work / f"{name}.c"
                    copy.write_text(source.replace(original, new), encoding="ascii")
                    # The copied source still resolves its relative headers from src/wdm.
                    exe = build(fixture, f"{mode}-{name}", native,
                                [f'/D{define}="{copy.name}"', f"/I{work}", f"/I{HERE.parent}"])
                    if exe is None:
                        failed = True
                        continue
                    test = run([exe, case])
                    if test.returncode == 1 and any(
                            line.startswith("FAIL line ") and assertion in line
                            for line in test.stdout.splitlines()):
                        print(f"PASS {fixture} {mode} {name} fails the expected check", flush=True)
                    else:
                        print(test.stdout + test.stderr, end="", flush=True)
                        print(f"FAIL {fixture} {mode} {name} did not fail: {assertion}", flush=True)
                        failed = True
    return int(failed)


if __name__ == "__main__":
    sys.exit(main())
