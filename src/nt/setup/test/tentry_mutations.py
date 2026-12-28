# SPDX-License-Identifier: GPL-2.0-or-later
"""Check that the entry fixture detects regressions in log admission and diagnostics."""
from pathlib import Path
import shutil
from tempfile import TemporaryDirectory


MUTATIONS = (
    ("NT 3.x: the logon run does not wait for the dialog",
     "args.shellitems && FAMILY == SETUP_NT34 && !real_shell_wait(&system_adapter)",
     "args.shellitems && 0", "!continued && !shell_helpers"),
    ("NT 3.x: items left to the next logon are reported",
     "        if (status == PORT_DEFERRED) {", "        if (status == PORT_DEFERRED && 0) {",
     "shell_helpers == 1 && code == EXIT_DONE && !dialogs"),
    ("Windows 2000 to 7: the restart port does not get the request",
     "    system_adapter.request = &args.request;\n    real_fill_restart(&system_adapter, &ports.restart);",
     "    real_fill_restart(&system_adapter, &ports.restart);", "restarts == 1 && !restarts_refused"),
    ("window: the I2C box starts ticked", "facts.device_missing | (FAMILY == SETUP_NT34 ? CMP_HIDI : 0)",
     "facts.device_missing", "box_offers == 3 && box_ticks == 2"),
    ("window: a click on the I2C box keeps the plan", "        args.request.selected = boxes.selected;",
     "        ;", "box_plan_count == 3"),
    ("window: the uninstall offers the I2C box", "                 args.request.operation != SETUP_UNINSTALL;",
     "                 1;", "!box_offers"),
    ("host commands run without being named", '        append("Setup will also prepare rdc-winwdm for these USB drivers:\\r\\n");\n'
     '        if (facts.host_fix & HOST_REGISTER)', "        if (0)", ', "HOSTCTL host register")'),
    ("a failed host command is ignored", "        if (!host_commands())", "        if (host_commands() && 0)",
     "!host_applied"),
    ("the note comes after the host commands", "    if (!real_host_note(done | fix))\n        return 0;\n", "",
     '"note;host register;early on;note;"'),
    ("the host is judged by the facts before the claim", "        if (fix != facts.host_fix || note != facts.host_note || facts.pending || facts.concurrent)", "        if (0)",
     "!host_commands_run[0]"),
    ("a failed preparation is not taken back", "(host.asked || facts.host_note) &&", "0 &&",
     "host_given_back == 1"),
    ("plain text: the internal steps stay on show", "    return provider_entry || (display.console &&",
     "    return 1 || (display.console &&", "RDC WinHID Setup will install:"),
    ("stdout plain text: the preview loses the internal steps",
     "    return provider_entry || (display.console && args.request.mode == SETUP_PREVIEW);",
     "    return provider_entry != NULL;", "Plan: result "),
    ("window: /purge outlives the removal it came with",
     "        args.request.purge = purge && (facts.recorded_components & ~args.request.selected);\n", "",
     "box_purges == 1"),
    ("window: a changed box is not named", "    choice->clicked = changed;\n", "    choice->clicked = 0;\n",
     "devices_changes()"),
    ("window: a stale plan forgets a typed /purge", "purge = args.request.purge || purge_taken,",
     "purge = args.request.purge,", "seen > 3 && box_plan_count == 3"),
    ("a driver held for its own reason names the status program",
     "!lstrcmpiA(p->blocked_targets[i].object.name, \"RDCHID\\\\RDCHMON.EXE\")", "1",
     "plan.blocked == CMP_COMMON && !strstr"),
    ("an undo asks to continue the change", "args.recover || undo ? \"Reverse the", "args.recover ? \"Reverse the",
     "Reverse the recorded transaction?"),
    ("plain text: a file in use is not named", "b.reason == REASON_LOADED && setup_blocked_event(p, j, &seen)", "0",
     "RDCHCF32.EXE"),
    ("a platform bus driver is said to be missing", "facts.platform_setup && !facts.i2c_bus_ready", "0",
     "has no I2C bus driver"),
    ("window: the serial box is not carried into the plan",
     "            args.serial = (boxes.selected & CMP_SERIAL) ? 1 : -1;\n", "", "args.serial == 1"),
    ("window: the lists lose the baud rate", "    if (baud[0]) {\n        lstrcatA(name, \" \");",
     "    if (0) {\n        lstrcatA(name, \" \");", "serial_lists()"),
    ("plain text: an unchanged driver is listed", "changed & kept);\n        component_list",
     "e.selected | (changed & CMP_COMMON));\n        component_list", "install or update:"),
    ("plain text: a recovery lists the plan it reverses", "    if (undo)\n        return;\n    setup_event",
     "    setup_event", "!text[0] && plan.count"),
    ("plain text: a pending check asks for nothing", "        else if (code == EXIT_PENDING && reason == REASON_PENDING &&",
     "        else if (0 &&", "without /yes"),
    ("continuing with /noi2c installs the I2C drivers", "        (args.i2c && ((args.i2c > 0) !=",
     "        (0 && ((args.i2c > 0) !=", "code == EXIT_REFUSED && shell_summary"),
    ("a change that waited for the restart is left at the logon", "    looked = setup_inspect(&apply_port, work, &r.displayed).code;\n    if (r.displayed.sequence && setup_finishable(work)) {",
     "    looked = setup_inspect(&apply_port, work, &r.displayed).code;\n    if (0) {", "continued == 1"),
    ("plain text: the I2C controller driver is not named", "            changed |= LIST_BUS;", "            ;",
     "Driver for the I2C controller"),
    ("plain text: a shared row names a driver that stays", "        if (s->action == STEP_INVENTORY)\n            continue;\n", "",
     "install or update:"),
    ("plain text: the programs that go are said to stay", "(kept ? CMP_COMMON : 0)", "CMP_COMMON",
     "status programs"),
    ("plain text: a driver that waits for the restart is said to go", "(e.selected | p->request.selected) & all",
     "e.selected & all", "plan.selected == CMP_PS2"),
    ("plain text: an undo reads like the change", "    undo = setup_reversing(work);", "    undo = 0;",
     "Setup is undoing a change"),
    ("plain text: one driver is named twice", "        if (j < i)\n            continue;",
     "        if (0)\n            continue;", "Not possible now"),
    ("plain text: a driver that goes is not named",
     "(recorded | LIST_BUS | CMP_COMMON) & changed & ~kept", "0", "will remove:"),
    ("plain text: /purge does not say what goes", "        if (changed && p->request.purge)",
     "        if (0)", "Saved settings and calibration"),
    ("plain text: every removal is said to take the settings", "        if (changed && p->request.purge)",
     "        if (changed)", '!strstr(text, "Saved settings")'),
    ("plain text: settings go when nothing is installed", "        if (changed && p->request.purge)",
     "        if (p->request.purge)", "RDC WinHID is not installed"),
    ("the logon leaves an earlier change to the next run", "    if (r.displayed.sequence && setup_finishable(work)) {",
     "    if (0) {", "!between.open && between.items == 1"),
    ("a blocked part keeps the shell items away", "result->code == EXIT_DONE || setup_closed(work) ? 2 : 0;",
     "result->code == EXIT_DONE ? 2 : 0;", "!between.open && between.items == 1"),
    ("the logon finishes beside another Setup", "    if (((p->selected | p->request.previous) & SETUP_HOSTED_COMPONENTS) &&\n        !real_host_claim(",
     "    if (0 &&\n        !real_host_claim(", "between.open && !between.items"),
    ("a removal that ends at the logon keeps the host", "        if (done)\n            give_host_back();\n", "",
     "!between.open && host_given_back == 1"),
    ("window: a long controller name is cut off", "                if (!serial_from_lists(&pick))",
     "                if ((setup_ui_copy(args.request.serial, pick.choice, sizeof(args.request.serial)), 0))",
     '"COM2 115200 pm6000"'),
    ("window: the short form of PenMount is not known", "        else if ((word[i][0] | 32) == 'p' && (word[i][1] | 32) == 'm') {",
     "        else if (0) {", '"COM2 115200 pm6000"'),
    ("a logon before the restart of an undo takes RunOnce", "        if (setup_undo_waits(work))\n            (void)finish_recorded(work, &r);\n",
     "", "continued == (i == 1 ? 1U : 0U) && between.open"),
    ("the logon undoes a change unasked", "        if (setup_undo_waits(work))\n", "        if (1)\n",
     "continued == (i == 1 ? 1U : 0U) && between.open"),
    ("plain text: the restart is not named", "    if (e.restart)\n        append(\"Windows must",
     "    if (0)\n        append(\"Windows must", "RDC WinHID Setup will install:"),
    ("the entry repeats the worker's result", "if (x64_launch(&system_adapter, &args, &result)) {",
     "if (x64_launch(&system_adapter, &args, &result) && !args.request.family) {",
     "worker_asked && !output[0]"),
    ("the native worker serves another family", "!entry && FAMILY == SETUP_NT_X64 && !SETUP_NATIVE_WORKER",
     "!entry && FAMILY != SETUP_NT34 && !SETUP_NATIVE_WORKER", "worker_sessions == 3"),
    ("drop cancellation recovery guidance",
     "if (applied->prompt_interrupted)", "if (0)",
     "Windows installation was cancelled"),
    ("cap NT 5 minor versions",
     "version_at_least(s, 5, 0)",
     "((s->os_major == 5 && s->os_minor <= 2) ||\n"
     "                (s->os_major == 6 && s->os_minor <= 1))",
     "matches(&candidate, SETUP_NT_X86)"),
    ("cap x86 at Windows 7",
     "version_at_least(s, 5, 0)",
     "version_at_least(s, 5, 0) && !version_at_least(s, 6, 2)",
     "matches(&candidate, SETUP_NT_X86)"),
    ("stdout cleanup guidance omitted",
     "    show_removal_command(&result.removal_command);",
     "    if (!display.console)\n        show_removal_command(&result.removal_command);",
     "strstr(output, first) && strstr(output, second)"),
    ("stdout later cleanup guidance omitted",
     "            show_removal_command(&notice->command);",
     "            if (!display.console)\n                show_removal_command(&notice->command);",
     "strstr(output, first) && strstr(output, second)"),
    ("preview drops blocked masks and rows", "!preview_blocked_valid(&reply) ||",
     "(preview_blocked_valid(&reply) && event->blocked) ||", "blocked mask 65536"),
    ("preview admits an invalid target disposition", "(b->pending != 0 && b->pending != 1)",
     "(b->pending < 0)", 'code == 1 && !strstr(output, "Blocked 2")'),
    ("stdout emits a retained instance", "!display.console && result.retained &&",
     "result.retained &&", "PRIVATEINSTANCE"),
    ("stdout emits a cleanup command path",
     r'append(display.console ? "\"SETUP.EXE\" /UNINSTALL" : bytes);',
     "append(bytes);", "PRIVATEINSTANCE"),
    ("preview accepts a wrong caller", "reply.caller != caller || ", "(caller && !caller) || ",
     "code == 1 && launches == 1 && !native_opens && !opens"),
    ("preview accepts a stale session", " || reply.session != session", " || (session && !session)",
     "code == 1 && launches == 1 && !native_opens && !opens"),
    ("preview accepts a different operation", "reply.operation != args.request.operation || ", "",
     "code == 1 && launches == 1 && !native_opens && !opens"),
    ("preview accepts a reply with changed plan evidence", "reply.reply_digest != setup_provider_preview_digest(&reply) ||",
     "(reply.reply_digest != setup_provider_preview_digest(&reply) && !reply.observation) ||",
     "code == 1 && launches == 1 && !native_opens && !opens"),
    ("offer resume without confirmed peer continuation",
     'if (result.reason == REASON_PENDING)\n                    append("Continue or recover',
     'if (result.reason == REASON_PENDING && provider)\n                    pending_command(path, "/RESUME");\n'
     '                if (result.reason == REASON_PENDING)\n                    append("Continue or recover',
     '!strstr(output, "/RESUME")'),
    ("render an unchecked retained object",
     "!display.console && result.retained && setup_provider_retained_name(result.retained)",
     "result.retained", 'code == 0 && !strstr(output, "private")'),
    ("preview drops the pending owner", "lstrcpyA(result.other_owner, reply.record_owner);",
     'result.other_owner[0] = 0;', 'strstr(output, "Record owner: OTHER")'),
    ("wrong preview image", 'static const char suffix[] = "\\\\AMD64\\\\SETUP.EXE";',
     'static const char suffix[] = "\\\\SETUP.EXE";', "strcmp(worker_image"),
    ("preview requests a writer", 'image, "/LIST", &reply',
     'image, "/UNINSTALL", &reply', "strcmp(worker_switch"),
    ("preview trusts a restart disposition", "event->result != EXIT_FAILED && event->result != EXIT_OWNER",
     "event->result != EXIT_FAILED && event->result != EXIT_OWNER && event->result != EXIT_RESTART",
     "code == 1 && launches == 1 && !native_opens && !opens"),
    ("preview accepts another owner", "lstrcmpiA(reply.owner, provider_entry->manifest->id) ||",
     "0 ||", "code == 1 && launches == 1 && !native_opens && !opens"),
    ("preview accepts a truncated reply", "reply.length != sizeof(reply)",
     "reply.length > sizeof(reply)", "code == 1 && launches == 1 && !native_opens && !opens"),
    ("child uses ordinary grammar", "entry->role == PROVIDER_LIST_CHILD, &args",
     "0, &args", "code == 1 && !native_opens && !launches && !opens && !writer_locks"),
    ("preview opens a log", "if (args.request.mode == SETUP_PREVIEW)\n        return 1;",
     "if (args.request.mode == SETUP_PREVIEW && !provider_entry)\n        return 1;",
     "code == 0 && !launches && native_reads && !opens && !writer_locks && !decisions"),
    ("preview takes writer exclusion",
     "status = apply_port.facts ? apply_port.facts(apply_port.context, &facts) : PORT_FAILURE;",
     "if (args.request.mode == SETUP_PREVIEW) apply_port.lock(apply_port.context);\n"
     "        status = apply_port.facts ? apply_port.facts(apply_port.context, &facts) : PORT_FAILURE;",
     "code == 0 && !launches && native_reads && !opens && !writer_locks && !decisions"),
    ("launcher also runs on installed preview",
     "else if (entry && entry->role == PROVIDER_MEDIA_LAUNCHER)",
     "else if (entry && (entry->role == PROVIDER_MEDIA_LAUNCHER ||\n"
     "                      args.request.mode == SETUP_PREVIEW))",
     "code == 0 && !launches && native_reads && !opens && !writer_locks && !decisions"),
    ("provider takes mixed-view facts", "facts.arch != system_adapter.arch || !facts.native_view",
     "facts.arch != system_adapter.arch", "code == 1 && !launches && native_reads && !opens"),
    ("pending result loses code 4", "inspected.code = EXIT_PENDING;",
     "inspected.code = EXIT_REFUSED;", 'strstr(output, "Work pending")'),
    ("provider skips the plan decision", "shown = show_choice(can_apply && interactive, choice ? &boxes : NULL);",
     "shown = show(can_apply && interactive && !provider_entry);",
     "decision_questions == 1"),
    ("ancestor ACL skipped", "if (append_log && !protected_log_handle(parent, &security, 1))",
     "if (append_log && !valid_handle(parent))", "!seeked && (!opens || creates == CREATE_NEW)"),
    ("owner accepted", "        !trusted_log_sid(s, owner) ||\n", "",
     "code == 2 && opens && !seen && !logged[0]"),
    ("untrusted ACE accepted", "(!directory || (ace->Mask & LOG_PARENT_MUTATE))",
     "(directory && !directory)", "code == 2 && opens && !seen && !logged[0]"),
    ("untrusted file ACE accepted", "(!directory || (ace->Mask & LOG_PARENT_MUTATE))",
     "(directory && (ace->Mask & LOG_PARENT_MUTATE))", "code == 2 && opens && !seen && !logged[0]"),
    ("ancestor add-file rejected", "WRITE_OWNER | FILE_DELETE_CHILD",
     "WRITE_OWNER | FILE_ADD_FILE | FILE_DELETE_CHILD", "creates == OPEN_ALWAYS && seeked == 1"),
    ("inherit-only ACE applied", "if (ace->Header.AceFlags & INHERIT_ONLY_ACE)",
     "if (ace->Header.AceFlags & 0)", "creates == OPEN_ALWAYS && seeked == 1"),
    ("NT 5 DACL inherits", "s->descriptor.Control |= SE_DACL_PROTECTED;",
     "s->descriptor.Control |= 0;", "creates == CREATE_NEW && protected_dacl == 2"),
    ("volume mismatch accepted", "info.dwVolumeSerialNumber == serial",
     "(info.dwVolumeSerialNumber || !serial)", "code == 2 && opens && !seen && !logged[0]"),
    ("pending backup ignored", "                            facts.pending ? 1 :\n", "",
     'strstr(logged, "Backup status 1")'),
    ("status program guidance omitted", "    render_agent(applied->agent_held);\n", "",
     "r.agent_held == 1 && strstr"),
    ("status program restart guidance omitted", "    else if (held == 2)\n", "    else if (0)\n",
     "r.agent_held == 2 && strstr"),
    ("input check guidance shown for a held status program",
     "!applied->other_owner[0] && !applied->agent_held)",
     "!applied->other_owner[0])", "r.agent_held == 1 && strstr"),
    ("restart guidance claims the program ended",
     'append("RDCHMON did not confirm that it released its keys.',
     'append("RDCHMON ended without confirming its key releases.', "r.agent_held == 2 && strstr"),
    ("foreign serial key unnamed",
     "    if (applied->retained && applied->retained->kind == OBJ_KEY) {", "    if (0) {", "r.retained == &key && strstr"),
    ("serial port refusal unreported", "    if (system_adapter.serial_refused[0]) {", "    if (0) {",
     "system_adapter.serial_refused[0] && strstr"),
    ("plan omits status program guidance",
     "    if (display.facts_read && facts.agent_held)\n", "    if (0)\n",
     "plan.blocked && facts.agent_held"),
    ("plan names the status program without a hold",
     "    if (display.facts_read && facts.agent_held)\n",
     "    if (display.facts_read)\n", "plan.blocked && !facts.agent_held"),
    ("shell item summary unnamed",
     "if (!target->shell_item || target->status == PORT_OK || target->status == PORT_NO_CHANGE)",
     "if (1)", 'strstr(logged, "Recorded transaction pending.") && line'),
    ("shell item summary names verified items",
     "if (!target->shell_item || target->status == PORT_OK || target->status == PORT_NO_CHANGE)",
     "if (!target->shell_item)", 'strstr(logged, "Recorded transaction pending.") && line'),
    ("recovery directions omitted", "if (reason == REASON_RECORD || reason == REASON_RECOVERY)",
     "if (reason == REASON_RECORD)", 'code == 1 && strstr(logged, "manual recovery")'),
    ("control set ignored", "status == PORT_OK && facts.control_set && facts.inventory_complete",
     "status == PORT_OK && facts.inventory_complete", '!strstr(logged, "Owners stock PS/2")'),
    ("inventory ignored", "status == PORT_OK && facts.control_set && facts.inventory_complete",
     "status == PORT_OK && facts.control_set", '!strstr(logged, "Owners stock PS/2")'),
    ("missing Temp directory left missing", "        CreateDirectoryA(path, &security.attributes);\n",
     "", "temp_made == 1 && temp_private"),
    ("Temp directory made open to all", "CreateDirectoryA(path, &security.attributes);",
     "CreateDirectoryA(path, NULL);", "temp_made == 1 && temp_private"),
    ("Temp directory without its access list",
     "SetSecurityDescriptorDacl(&s->descriptor, TRUE, acl, FALSE)",
     "SetSecurityDescriptorDacl(&s->descriptor, TRUE, NULL, FALSE)", "temp_made == 1 && temp_private"),
    ("numbered slots capped", "slot <= 99", "slot <= 3", "numbered_attempts == 5"),
    ("numbered files opened for append", "open_log_path(path, 0, &try_numbered)",
     "open_log_path(path, 1, &try_numbered)", "numbered_attempts == 5"),
    ("all create errors treated as collisions",
     "(error == ERROR_FILE_EXISTS || error == ERROR_ALREADY_EXISTS)",
     "(error || !error)", "numbered_attempts == 1"),
    ("fallback notice missing from log",
     'if (display.log_fallback)\n        append("The default Setup log failed. Using the fallback Setup log.\\r\\n");',
     "if (display.log_fallback)\n        append(\"\");", 'strstr(logged, "fallback")'),
)


# The altered copies find ../../include through the Setup folder itself.
SETUP = Path(__file__).resolve().parent.parent


def fixture(build, setup, console, compiler, invoke, mutant=None):
    cmd, output, include, env = compiler()
    cmd.remove("/Za")
    env.update(TEMP=str(build), TMP=str(build), TMPDIR=str(build))
    exe = build / f"tentry-{console}.exe"
    sources = [setup / name for name in
               ("test/tentry.c", "setupplan.c", "setupapply.c", "setupargs.c")]
    built = invoke(cmd + [include + str(setup), include + str(SETUP), f"/DSETUP_CONSOLE={console}",
                          *map(str, sources), output + str(exe), "/link",
                          "user32.lib"], build, env)
    if built.returncode:
        label = f"mutant '{mutant}' did not build; its replacement text must compile" if mutant else "fixture build failed"
        raise SystemExit(f"{label}\n{built.stdout}{built.stderr}")
    return invoke([str(exe)], build, env)


def run_entry_mutations(build, setup, compiler, invoke):
    if compiler()[1] != "/Fe":
        return
    with TemporaryDirectory(prefix="entry-", dir=build) as temporary:
        # setupui.h names ../../include, as in the source tree.
        work = Path(temporary) / "nt/setup"
        (work / "test").mkdir(parents=True)
        (Path(temporary) / "include").mkdir()
        shutil.copyfile(setup.parents[1] / "include/rdchver.h", Path(temporary) / "include/rdchver.h")
        sources = ("setupmain.c", "setupplan.c", "setupapply.c", "setupargs.c",
                   "realsys.c", "setupreal.c", "setupui.c")
        for path in [*(setup / name for name in sources), *setup.glob("*.h")]:
            shutil.copyfile(path, work / path.name)
        shutil.copyfile(setup / "test/tentry.c", work / "test/tentry.c")
        shutil.copytree(setup.parents[1] / "win32/setupwiz", Path(temporary) / "win32/setupwiz")
        for name, old, new, expected in MUTATIONS:
            target = work / ("setupui.c" if any(s in old for s in ("choice->clicked = changed", "baud[0]", "word[i]")) else "setupmain.c")
            source = target.read_text(encoding="ascii")
            if source.count(old) != 1:
                raise SystemExit(f"Expected one entry mutation site for {name}")
            target.write_text(source.replace(old, new), encoding="ascii")
            for console in ((1,) if name.startswith("stdout ") else
                            (0,) if name.startswith("window: ") else (0, 1)):
                reading = fixture(work, work, console, compiler, invoke, name)
                if reading.returncode != 1 or not any(
                    line.startswith("FAIL ") and expected in line
                    for line in reading.stdout.splitlines()
                ):
                    raise SystemExit(f"{name} not detected in entry {console}\n"
                                     f"{reading.stdout}{reading.stderr}")
            target.write_text(source, encoding="ascii")
            print(f"Setup entry detected {name}")
