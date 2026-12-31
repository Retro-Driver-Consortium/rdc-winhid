# SPDX-License-Identifier: GPL-2.0-or-later
"""Exercise calmain's initial exits, binding creation and capture failures on the host."""

import argparse
import os
from pathlib import Path
import re
import subprocess
import sys
from tempfile import TemporaryDirectory

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / 'test'))
import guard    # noqa: E402  keeps the program away from this PC


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--watcom', type=Path, required=True)
    parser.add_argument('--temp-root', type=Path, required=True)
    parser.add_argument('--source', type=Path,
                        default=Path(__file__).resolve().parents[1] / 'calmain.c')
    args = parser.parse_args()
    source = args.source.read_text(encoding='ascii')
    identity = re.search(r'^        if \(run(?:\.|->)result != CAL_OK\) \{\n.*?^        \}',
                         source.split('static int run_command(', 1)[1], re.M | re.S).group()
    identity = identity.replace('run->', 'run.')
    elevation = re.search(r'^    if \(args->elevated\).*?\n    n = GetModuleFileNameA',
                          source, re.M | re.S).group().rsplit('\n', 1)[0]
    binding = re.search(r'^static enum cal_store_outcome create_binding\(.*?^\}',
                        source, re.M | re.S).group()
    same_owner = re.search(r'^static int same_owner\(.*?^\}', source, re.M | re.S).group()
    retry = re.search(r'^        count = census\(rows, run(?:\.|->)selected.source == CAL_SERIAL \? &handle : NULL\);'
                      r'\n        for \(used = 0;.*?^        run(?:\.|->)selected = rows\[used\];',
                      source, re.M | re.S).group().replace('run->', 'run.')
    capture = re.search(r'^static int capture\(struct cal_run \*run, .*?^\}',
                        source, re.M | re.S).group()
    finish = re.search(r'^    if \(cal_store_release\(store\) != CAL_STORE_OK\) result = CAL_FAIL;'
                       r'\n    cal_session_end\(&run->session\);\n\nfinish:'
                       r'.*?^    if \(result == CAL_FAIL && outcome',
                       source, re.M | re.S).group().rsplit('\n', 1)[0]
    command = re.search(r'^int cal_command_line\(.*?^\}', source, re.M | re.S).group()
    no_screen = re.search(r'^static int no_touch_screen\(.*?^\}', source, re.M | re.S).group()
    unavailable = re.search(r'^static const char \*no_calibration\(.*?^\}', source, re.M | re.S).group()
    chooser = re.search(r'^    if \(selected < 0\) \{\n.*?^    \}', source, re.M | re.S).group().replace('goto done;', 'break;')
    first = re.search(r'^            choice = cal_window_choose\(.*?^        \}', source, re.M | re.S).group().rsplit('\n', 1)[0]
    scoped = re.search(r'^        if \(scope && \(!run->root .*?^        \}', source, re.M | re.S).group()
    harness = r"""
#include <stdio.h>
#include <string.h>
#include <windows.h>
#undef MB_OK
enum { CAL_DONE, CAL_SKIP, CAL_CANCEL, CAL_FAIL, CAL_RESTART, CAL_UNAVAILABLE_EXIT, CAL_ALREADY_USABLE };
enum { CAL_OK, CAL_STALE, CAL_REFUSED, CAL_UNAUTHORIZED, CAL_UNSUPPORTED, CAL_MALFORMED,
       CAL_DISPLAY_CHANGED, CAL_CANCELLED, CAL_RETRY_OR_CANCEL, CAL_PREVIEW_RETRY };
enum { CAL_WDM, CAL_SERIAL, CAL_TSER };
enum { RDCH_ST_S_PRESENT = 1 };
enum { RDCH_ST_KIND_PAD = 1, RDCH_ST_KIND_SCREEN, RDCH_ST_KIND_PEN };
struct cal_choice {
    int source;
    struct { unsigned id, generation, kind, state, fit_required, cal_valid; } row;
};
enum { MB_OK };
static unsigned dialogs;
static const char *message;
static unsigned shown;
static DWORD windows_version = 5;
#define GetVersion() windows_version
UNAVAILABLE_FUNCTION
void box(const char *text, int flags)
{
    (void)flags;
    ++dialogs;
    message = text;
}
static int cal_unavailable_exit(int started)
{
    return started ? CAL_FAIL : CAL_UNAVAILABLE_EXIT;
}
static const void *identity_scope; /* set for a run Setup scoped */
static unsigned identity_shown; /* windows the person has seen by then */
static int initial_identity(int status)
{
    struct { int result, started; } run;
    struct { int setup; } args;
    const void *scope = identity_scope;
    int result;
    args.setup = 0;
    run.started = 0;
    run.result = status;
    shown = identity_shown;
    do {
IDENTITY_BRANCH
        result = CAL_DONE;
    } while (0);
    return result;
}
static int setup_port_matches;
static int setup_serial_port(const void *run, const char *setting, int *port)
{
    (void)run; (void)setting; (void)port;
    return setup_port_matches;
}
static int same_name(const char *a, const char *b)
{
    return !strcmp(a, b);
}
#define same_text same_name
/* A screen whose settings are not the ones Setup recorded. */
static int scope_mismatch(const char *recorded, int port_matches, int started)
{
    struct {
        const char *root;
        struct { int source; } selected;
        struct { struct { const char *binding; } identity; } session;
        int started;
    } state, *run = &state;
    struct { const char *serial; } given = {""}, *scope = &given;
    const char *binding = recorded;
    int port = 0, result;
    state.root = "root";
    state.selected.source = CAL_SERIAL;
    state.session.identity.binding = "SER_COM2_ELO";
    state.started = started;
    setup_port_matches = port_matches;
    do {
SCOPE_BRANCH
        result = CAL_DONE;
    } while (0);
    return result;
}
#undef same_text
/* The device chooser whose window could not open. */
static int chooser_failed(int handoff, int setup)
{
    struct { int setup; } args;
    int selected = -2, result = CAL_DONE;
    args.setup = setup;
    do {
CHOOSER_BRANCH
    } while (0);
    return result;
}
/* The first-use question, with what its window returns. */
static int first_answer;
static int cal_window_choose(const char *title, const char *const *choices, unsigned count)
{
    (void)title; (void)choices; (void)count;
    return first_answer;
}
static int setup_command_run(void *c)
{
    (void)c;
    return CAL_SKIP;
}
static int first_question(int answer)
{
    static const char *const choices[] = { "Calibrate now", "Later" };
    int choice, result = CAL_DONE;
    void *c = NULL;
    first_answer = answer;
    shown = 0;
    do {
FIRST_BRANCH
    } while (0);
    return result;
}
static int elevation_exit(int elevated)
{
    struct { int elevated; } input, *args = &input;
    input.elevated = elevated;
ELEVATION_BRANCH
    return -1;
}
static int check(const char *name, int result, int expected, const char *text)
{
    unsigned count = text != NULL;
    int ok = result == expected && dialogs == count &&
             (!text || (message && !strcmp(message, text)));
    if (!ok)
        fprintf(stderr, "%s: exit %d, %u dialogs, %s\n",
                name, result, dialogs, message ? message : "(none)");
    dialogs = 0;
    message = NULL;
    return ok;
}
enum cal_store_outcome {
    CAL_STORE_OK, CAL_STORE_UNAVAILABLE, CAL_STORE_UNCONFIRMED, CAL_STORE_STALE,
    CAL_STORE_KEY_CONFLICT
};
enum { CAL_STORE_9X, CAL_STORE_NT };
struct cal_run {
    const char *root;
    struct cal_choice selected;
    int started, reported, confirm_blank, key_conflict, result;
    struct { struct { int store; } identity; int begin_attempted; } session;
};
static unsigned opens, creates;
static const char *created_path;
static REGSAM binding_view(const struct cal_run *run)
{
    (void)run;
    return 0;
}
static enum cal_store_outcome check_binding(void *context)
{
    (void)context;
    return CAL_STORE_OK;
}
static LONG mock_open(HKEY parent, LPCSTR path, DWORD options, REGSAM access,
                      PHKEY key)
{
    (void)parent;
    (void)path;
    (void)options;
    (void)access;
    ++opens;
    *key = (HKEY)1;
    return ERROR_SUCCESS;
}
static LONG mock_create(HKEY parent, LPCSTR path, DWORD reserved, LPSTR type,
                        DWORD options, REGSAM access, LPSECURITY_ATTRIBUTES security,
                        PHKEY key, LPDWORD disposition)
{
    (void)parent;
    (void)reserved;
    (void)type;
    (void)options;
    (void)access;
    (void)security;
    ++creates;
    created_path = path;
    *key = (HKEY)2;
    *disposition = REG_CREATED_NEW_KEY;
    return ERROR_SUCCESS;
}
static LONG mock_close(HKEY key)
{
    (void)key;
    return ERROR_SUCCESS;
}
#define RegOpenKeyExA mock_open
#define RegCreateKeyExA mock_create
#define RegCloseKey mock_close
BINDING_FUNCTION
static int check_binding_path(const char *path, const char *relative)
{
    struct cal_run run;
    enum cal_store_outcome result;
    int ok;
    run.root = "SYSTEM\\Service";
    run.session.identity.store = CAL_STORE_NT;
    opens = creates = 0;
    created_path = NULL;
    result = create_binding(&run, path);
    if (relative)
        ok = result == CAL_STORE_OK && opens == 1 && creates == 1 &&
             created_path && !strcmp(created_path, relative);
    else
        ok = result == CAL_STORE_UNAVAILABLE && !opens && !creates;
    if (!ok)
        fprintf(stderr, "Binding path %s: outcome %d, %u opens, %u creates\n",
                path, result, opens, creates);
    return ok;
}
SAME_OWNER
static struct cal_choice live_rows[2];
static unsigned census(struct cal_choice *rows, HANDLE *serial)
{
    if (serial) return 0;
    memcpy(rows, live_rows, sizeof live_rows);
    return 2;
}
static int retry_choice(struct cal_run *state)
{
    struct cal_run run = *state;
    HANDLE handle = (HANDLE)1;
    struct cal_choice rows[2];
    int result = CAL_DONE;
    unsigned count, used;
    do {
RETRY_BRANCH
    } while (0);
    *state = run;
    return result;
}
static int slot_reuse(void)
{
    struct cal_run run = {0};
    int result, ok;
    struct cal_choice selected = {CAL_WDM, {3, 21, 1, RDCH_ST_S_PRESENT}};
    struct cal_choice peer = {CAL_WDM, {4, 22, 1, RDCH_ST_S_PRESENT}};
    struct cal_choice replacement = {CAL_WDM, {3, 23, 1, RDCH_ST_S_PRESENT}};

    run.selected = live_rows[0] = selected;
    run.started = 1;
    live_rows[1] = peer;
    result = retry_choice(&run);
    ok = check("Same generation", result, CAL_DONE, NULL);
    /* Simulated slot reuse: the peer row stays and a new generation takes the slot. */
    live_rows[0] = peer;
    live_rows[1] = replacement;
    result = retry_choice(&run);
    ok &= check("Reused slot", result, CAL_FAIL, "The touch screen was disconnected.");
    if (run.selected.row.generation != selected.row.generation || !run.reported || !ok) {
        fprintf(stderr, "FAIL: stale retry preserved selected generation\n");
        return 0;
    }
    return ok;
}
struct cal_store { int held; };
static struct { int vxd; } app;
static unsigned released, ended;
static enum cal_store_outcome cal_store_release(struct cal_store *store)
{
    released += store->held;
    store->held = 0;
    return CAL_STORE_OK;
}
static void cal_session_end(void *session)
{
    (void)session;
    ++ended;
}
static int finish_save(struct cal_run *run)
{
    struct cal_store held = {1}, *store = &held;
    enum cal_store_outcome outcome = CAL_STORE_UNAVAILABLE;
    int result = CAL_FAIL;
    if (!store->held) goto finish;
SAVE_FINISH
done:
    return result;
}
static int display_before_save(void)
{
    struct cal_run run = {0};
    int result;
    /* Save authorization has received the latched display change and denied the write. */
    run.result = CAL_DISPLAY_CHANGED;
    run.started = 1;
    result = finish_save(&run);
    if (result != CAL_FAIL || run.result != CAL_DISPLAY_CHANGED || run.reported ||
        dialogs || released != 1 || ended != 1) {
        fprintf(stderr, "FAIL: Save propagated display change after cleanup\n");
        return 0;
    }
    return 1;
}
struct cal_store_snapshot { int present; };
struct cal_window { int changed; };
struct cal_ui { int unused; };
struct cal_clock { int unused; };
struct cal_options { int unused; };
struct rdch_cal_record { int unused; };
enum cal_key { CAL_KEY_NONE, CAL_KEY_CANCEL, CAL_KEY_ACCEPT, CAL_KEY_RETRY };
static unsigned prompts, latch_at, commits, closes, wrong_modes;
static void options(struct cal_options *opts, struct cal_store *store,
                    const struct cal_store_snapshot *baseline)
{
    (void)opts; (void)store; (void)baseline;
}
static int cal_window_open(struct cal_window *view, struct cal_ui *ui, struct cal_clock *clock)
{
    (void)ui; (void)clock;
    view->changed = 0;
    return 1;
}
static enum cal_key cal_window_ready(struct cal_window *view, int retry)
{
    /* capture() opens the start prompt first and a retry prompt after it. */
    if (retry != (prompts != 0)) ++wrong_modes;
    /* The prompt sees the latched display change and closes as cancelled. */
    if (++prompts == latch_at) {
        view->changed = 1;
        return CAL_KEY_CANCEL;
    }
    return latch_at ? CAL_KEY_ACCEPT : CAL_KEY_CANCEL;
}
static int cal_session_capture(void *session, struct cal_clock *clock, struct cal_ui *ui,
                               struct cal_options *opts, struct rdch_cal_record *record)
{
    (void)session; (void)clock; (void)ui; (void)opts; (void)record;
    return CAL_RETRY_OR_CANCEL;
}
static enum cal_store_outcome cal_store_commit(struct cal_store *store,
                                               struct rdch_cal_record *record,
                                               const struct cal_store_snapshot *baseline)
{
    (void)store; (void)record; (void)baseline;
    ++commits;
    return CAL_STORE_OK;
}
static void end_capture(void *run) { (void)run; }
static void cal_window_close(struct cal_window *view) { (void)view; ++closes; }
CAPTURE_FUNCTION
static int prompt_display(unsigned at, int expected, int result_code)
{
    struct cal_run run = {0};
    struct cal_store store = {0};
    struct cal_store_snapshot baseline = {0};
    enum cal_store_outcome outcome = CAL_STORE_UNAVAILABLE;
    int result;
    prompts = commits = closes = wrong_modes = 0;
    latch_at = at;
    result = capture(&run, &store, &baseline, &outcome);
    if (result != expected || run.result != result_code || commits || closes != 1 || dialogs) {
        fprintf(stderr, "prompt %u: exit %d, result %d, %u commits, %u closes, %u dialogs\n",
                at, result, run.result, commits, closes, dialogs);
        return 0;
    }
    return 1;
}
static int prompt_display_change(void)
{
    int ok = prompt_display(0, CAL_CANCEL, CAL_CANCELLED);
    if (!prompt_display(1, CAL_FAIL, CAL_DISPLAY_CHANGED) ||
        !prompt_display(2, CAL_FAIL, CAL_DISPLAY_CHANGED)) {
        fprintf(stderr, "FAIL: prompt display change reported as cancel\n");
        return 0;
    }
    return ok;
}
static int prompt_modes(void)
{
    unsigned at, expected[] = {1, 1, 2};
    for (at = 0; at < 3; ++at) {
        if (!prompt_display(at, at ? CAL_FAIL : CAL_CANCEL,
                            at ? CAL_DISPLAY_CHANGED : CAL_CANCELLED) ||
            prompts != expected[at] || wrong_modes) {
            fprintf(stderr, "FAIL: capture opened the wrong prompt mode\n");
            return 0;
        }
    }
    return 1;
}
/* How a whole run ends, with what it has put on the screen by then. */
enum { CAL_CMD_NONE, CAL_CMD_INVALID_SETUP, CAL_CMD_CAPTURE };
enum { CAL_SETUP_NONE };
#define CAL_MAX_CHOICES 2
struct cal_args { int command, handoff, setup; };
static int run_result;
static unsigned run_shows;
static int no_screen, run_no_screen, census_partial;
NO_SCREEN_FUNCTION
static struct cal_args cal_parse(const char *line)
{
    struct cal_args a = {CAL_CMD_CAPTURE, CAL_SETUP_NONE, 0};
    a.setup = *line == 's';
    return a;
}
static int setup_command(struct cal_args a)
{
    return a.setup;
}
static int run_command(struct cal_args a, HANDLE *child, struct cal_choice *rows,
                       unsigned count, const void *scope)
{
    (void)a; (void)child; (void)rows; (void)count; (void)scope;
    shown += run_shows;
    no_screen = run_no_screen;
    return run_result;
}
COMMAND_FUNCTION
static int ends(const char *line, int result, unsigned already, const char *text)
{
    run_result = result;
    run_shows = already;
    return check("Run's end", cal_command_line(line, NULL), result, text);
}
/* Only a run that found no screen at all says so. */
static int screens(void)
{
    static struct cal_choice rows[3];
    int ok = 1;
    rows[0].row.kind = RDCH_ST_KIND_PAD;
    rows[0].row.state = RDCH_ST_S_PRESENT;
    rows[1].row.kind = RDCH_ST_KIND_SCREEN;
    rows[1].row.state = 0;
    rows[2].row.kind = RDCH_ST_KIND_PEN;
    rows[2].row.state = RDCH_ST_S_PRESENT;
    ok &= !no_touch_screen(rows, 0);
    ok &= no_touch_screen(rows, 1);
    ok &= no_touch_screen(rows, 2);
    ok &= !no_touch_screen(rows, 3);
    census_partial = 1;
    ok &= !no_touch_screen(rows, 2);
    census_partial = 0;
    rows[1].row.state = RDCH_ST_S_PRESENT;
    ok &= !no_touch_screen(rows, 2);
    run_no_screen = 1;
    ok &= ends("", CAL_SKIP, 0, "No touch screen was found.");
    run_no_screen = 0;
    ok &= ends("", CAL_SKIP, 0, "Calibration is unavailable for this touch screen.");
    if (!ok) fprintf(stderr, "FAIL: no touch screen\n");
    return ok;
}
static int silent_exits(void)
{
    const char *none = "Calibration is unavailable for this touch screen.";
    int ok = ends("", CAL_SKIP, 0, none);
    ok &= ends("", CAL_FAIL, 0, none);
    ok &= ends("", CAL_UNAVAILABLE_EXIT, 0, none);
    ok &= ends("", CAL_FAIL, 1, NULL);
    ok &= ends("", CAL_DONE, 0, NULL);
    ok &= ends("", CAL_CANCEL, 0, NULL);
    ok &= ends("s", CAL_SKIP, 0, NULL);
    ok &= ends("s", CAL_FAIL, 0, none);
    ok &= ends("s", CAL_FAIL, 1, NULL);
    return ok;
}
int main(int argc, char **argv)
{
    int ok = 1;
    if (argc == 2) {
        if (!strcmp(argv[1], "slot-reuse")) return !slot_reuse();
        if (!strcmp(argv[1], "no-screen")) {
            if (silent_exits()) return 0;
            fprintf(stderr, "FAIL: a run ended without a window or a sentence\n");
            return 1;
        }
        if (!strcmp(argv[1], "display-save")) return !display_before_save();
        if (!strcmp(argv[1], "display-prompt")) return !prompt_display_change();
        if (!strcmp(argv[1], "prompt-mode")) return !prompt_modes();
        return 2;
    }
    ok &= slot_reuse();
    ok &= display_before_save();
    ok &= prompt_display_change();
    ok &= prompt_modes();
    ok &= check("Identity access", initial_identity(CAL_UNAUTHORIZED), 5, "Access denied");
    ok &= check("Identity transport", initial_identity(CAL_UNSUPPORTED), 5,
                "Calibration is unavailable for this touch screen.");
    ok &= check("Identity malformed", initial_identity(CAL_MALFORMED), 5,
                "Calibration is unavailable for this touch screen.");
    ok &= check("Identity refused", initial_identity(CAL_REFUSED), CAL_SKIP,
                "Calibration is unavailable for this touch screen.");
    windows_version = 0x1DB10106UL;
    ok &= check("Identity refused on Windows 7", initial_identity(CAL_REFUSED), CAL_SKIP,
                "Calibration is unavailable for this touch screen. If Windows reads it as a touch screen, "
                "calibrate it in Control Panel, Tablet PC Settings.");
    windows_version = 5;
    identity_scope = "";
    ok &= check("Identity refused in Setup's run", initial_identity(CAL_REFUSED), CAL_SKIP, NULL);
    identity_shown = 1;
    ok &= check("Identity refused after Setup's chooser", initial_identity(CAL_REFUSED), CAL_SKIP,
                "Calibration is unavailable for this touch screen.");
    identity_shown = 0;
    identity_scope = NULL;
    ok &= check("Identity stale", initial_identity(CAL_STALE), CAL_FAIL, NULL);
    ok &= check("Identity success", initial_identity(CAL_OK), CAL_DONE, NULL);
    ok &= silent_exits();
    ok &= screens();
    ok &= check("Setup's port differs", scope_mismatch("SER_COM2_ELO", 0, 1), CAL_FAIL,
                "Calibration is unavailable for this touch screen.");
    ok &= check("Setup's binding differs", scope_mismatch("SER_COM2_MTOUCH", 1, 0), 5,
                "Calibration is unavailable for this touch screen.");
    ok &= check("Setup's screen matches", scope_mismatch("SER_COM2_ELO", 1, 1), CAL_DONE, NULL);
    {
        const char *none = "Calibration is unavailable for this touch screen.";
        ok &= check("Chooser failed in Setup's run", chooser_failed(1, 1), CAL_FAIL, none);
        ok &= check("Chooser failed with /SETUP", chooser_failed(0, 1), CAL_FAIL, none);
        ok &= check("First question failed", first_question(-2), CAL_FAIL, none);
        ok &= check("First question closed", first_question(-1), CAL_CANCEL, NULL);
        ok &= check("First question later", first_question(1), CAL_SKIP, NULL);
        ok &= check("First question's run skipped", first_question(0), CAL_SKIP, none);
    }
    ok &= check("Elevation denied", elevation_exit(1), 5, "Access denied");
    ok &= check("Elevation proceeds", elevation_exit(0), -1, NULL);
    ok &= check_binding_path("SYSTEM\\Another\\Calibration\\id", NULL);
    ok &= check_binding_path("SYSTEM\\Service2\\Calibration\\id", NULL);
    ok &= check_binding_path("system\\SERVICE\\Calibration\\id", "Calibration\\id");
    return !ok;
}
"""
    harness = harness.replace('IDENTITY_BRANCH', identity).replace('ELEVATION_BRANCH', elevation)
    harness = harness.replace('BINDING_FUNCTION', binding).replace('SAME_OWNER', same_owner)
    harness = harness.replace('RETRY_BRANCH', retry).replace('SAVE_FINISH', finish)
    harness = harness.replace('CAPTURE_FUNCTION', capture).replace('COMMAND_FUNCTION', command).replace('NO_SCREEN_FUNCTION', no_screen)
    harness = harness.replace('UNAVAILABLE_FUNCTION', unavailable)
    harness = harness.replace('CHOOSER_BRANCH', chooser).replace('FIRST_BRANCH', first)
    harness = harness.replace('SCOPE_BRANCH', scoped.replace('run->session.identity', 'run->session.identity'))
    watcom = args.watcom.resolve()
    compiler = watcom / 'binnt64/wcl386.exe'
    with TemporaryDirectory(prefix='calexit-', dir=args.temp_root.resolve()) as folder:
        work = Path(folder)
        env = dict(os.environ, WATCOM=str(watcom), INCLUDE=os.pathsep.join(str(watcom / p) for p in ('h/nt', 'h')),
                   TEMP=folder, TMP=folder, TMPDIR=folder)
        env['PATH'] = str(compiler.parent) + os.pathsep + env['PATH']
        stand_ins = guard.build(watcom, work)

        def compile_fixture(code):
            (work / 'fixture.c').write_text(code, encoding='ascii')
            subprocess.run([str(compiler), '-bt=nt', '-q', '-wx', '-we', '-fe=fixture.exe',
                            'fixture.c', str(stand_ins)], cwd=work, env=env, check=True)
            guard.check(work / 'fixture.exe')

        exe = str(work / 'fixture.exe')
        compile_fixture(harness)
        subprocess.run([exe], cwd=work, env=env, check=True)
        for fixture, before, after, assertion in (
                ('no-screen', '(!args.setup || result == CAL_FAIL)', '(args.setup && result != CAL_FAIL)',
                 'a run ended without a window or a sentence'),
                ('slot-reuse', 'same_owner(&rows[used], &run.selected)',
                 '(same_owner(&rows[used], &run.selected) ||\n'
                 '                 (rows[used].source == run.selected.source &&\n'
                 '                  rows[used].row.id == run.selected.row.id))',
                 'stale retry preserved selected generation'),
                ('display-save', 'run->result == CAL_DISPLAY_CHANGED || ',
                 '', 'Save propagated display change after cleanup'),
                ('display-prompt', 'view.changed ? CAL_DISPLAY_CHANGED : CAL_CANCELLED',
                 'CAL_CANCELLED', 'prompt display change reported as cancel'),
                ('prompt-mode', '        key = cal_window_ready(&view, 1);\n',
                 '        key = cal_window_ready(&view, 0);\n',
                 'capture opened the wrong prompt mode')):
            if harness.count(before) != 1:
                raise SystemExit('Expected one mutation site for ' + fixture)
            compile_fixture(harness.replace(before, after))
            result = subprocess.run([exe, fixture], cwd=work, env=env,
                                    capture_output=True, text=True)
            failures = [line for line in result.stderr.splitlines() if line.startswith('FAIL: ')]
            if result.returncode != 1 or failures != ['FAIL: ' + assertion]:
                raise SystemExit('Expected ' + assertion + '\n' + result.stdout + result.stderr)
            print('Rejected ' + fixture + ' regression at ' + assertion)
        return 0


if __name__ == '__main__':
    raise SystemExit(main())
