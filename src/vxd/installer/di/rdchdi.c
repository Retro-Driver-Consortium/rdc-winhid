/*
 * SPDX-License-Identifier: GPL-2.0-or-later
 *
 * rdchdi.c - RDCHDI.EXE, the Windows 95, 98 and Me device install helper
 * of Setup (record 0033 section 2). SETUP.EXE, a 32-bit program, starts it
 * once per job, written into a job file:
 *
 *   RDCHDI.EXE <version> <job file>
 *
 * (the job's operands are in the file because a 16-bit program's command
 * tail holds 126 characters, less than a device id and two paths;
 * rdc-usb-windows design record 27 section 4.1), and reads what the setup
 * engine answered from the result file the job names, whose END line, not
 * the exit code, is the contract.
 *
 * WHY 16-BIT. The device installer of these systems is SETUPX.DLL, a 16-bit
 * DLL whose routines take far pointers; no 32-bit import of it exists
 * (record 0033 section 2). This is a Win16 program in the large model,
 * built with Open Watcom against the Windows 98 DDK's setupx.h and
 * setupx.lib, which bind each routine by its ordinal in module SETUPX: a
 * system whose SETUPX.DLL lacks one refuses to load the image before
 * WinMain runs, and the probe job is how Setup learns that it loads
 * (record 0033 section 6.1, step 3). rdchdi.allow lists every ordinal,
 * each held to the exports of the seven editions.
 *
 * WHAT IT NEVER DOES (rdc-usb-windows design record 27 section 4.3): show
 * a window of its own, write the registry itself (what an INF section
 * says is written by the engine), touch a devnode other than the one
 * named, start a second job, retry, or run on a system other than the
 * seven of record 0033 section 3.2 or for a Setup of another version.
 * Exit codes, which nothing rests on: 0 the job ran to a verdict, 1
 * refused, 2 a line could not be written, 3 no result file.
 *
 * WINDOWS 95. The same jobs serve Windows 95's four editions, the install
 * job there doing without what its SETUPX.DLL lacks (di_system_95;
 * rdc-usb-windows design record 0057, step 5). The index job is refused
 * there, as rdc-usb-windows refuses it: the driver index is 98's.
 */

#include <windows.h>
#include <setupx.h>
#include "rdchdi_sys.h"
#include "rdchid-build.h"

/*
 * The string the packager finds in the image to check its version: a
 * 16-bit image has no PE version resource. The version is the build id
 * scripts/gen-build-id.py gives every image of one build, so SETUP.EXE and
 * the helper of one kit name the same one.
 */
const char rdchdi_stamp[] = "RDCHDI " RDCH_BUILD;

#define RDCHDI_EXIT_DONE      0
#define RDCHDI_EXIT_REFUSED   1
#define RDCHDI_EXIT_WRITE     2
#define RDCHDI_EXIT_NOFILE    3

/*
 * GetVersion's low word on Windows 95, 98 and Me: 3.95, the major version in
 * the low byte. Checked before the registry's build string, which is the
 * test that tells the editions apart.
 */
#define RDCHDI_WIN16_VERSION  0x5F03U

static DI_CMD g_cmd;
static DI_RUN g_run;
static char g_version_number[64];

static char g_jobtext[DI_JOBFILE_MAX + 1];

/*
 * The job file, read whole and shared (Setup wrote it and may still hold
 * it); NULL when it cannot be opened or is longer than DI_JOBFILE_MAX.
 */
static const char *rdchdiReadJob(LPSTR cmdline)
{
    static char version[DI_VERSION_MAX + 1];
    static char path[DI_JOBPATH_MAX + 1];
    OFSTRUCT of;
    HFILE f;
    UINT got;
    UINT i;
    if (!di_cmdline(cmdline, version, sizeof version, path, sizeof path)) {
        return NULL;
    }
    f = OpenFile(path, &of, OF_READ | OF_SHARE_DENY_NONE);
    if (f == HFILE_ERROR) {
        return NULL;
    }
    got = _lread(f, g_jobtext, DI_JOBFILE_MAX + 1);
    _lclose(f);
    if (got == HFILE_ERROR || got > DI_JOBFILE_MAX) {
        return NULL;
    }
    /*
     * A NUL inside the file would end the parser's text early and hide
     * what follows; made 0x01, it is a control byte, which no record may
     * hold, so the job is refused and the RESULT line before it still
     * reports the refusal.
     */
    for (i = 0; i < got; i++) {
        if (g_jobtext[i] == '\0') {
            g_jobtext[i] = '\x01';
        }
    }
    g_jobtext[got] = '\0';
    return g_jobtext;
}

static int rdchdiFinish(int code)
{
    di_emit(&g_run, di_out_end(&g_run.out));
    _lclose(g_run.file);
    if (g_run.bad) {
        return RDCHDI_EXIT_WRITE;
    }
    return code;
}

static int rdchdiRefuse(const char *reason, const char *detail)
{
    di_emit(&g_run, di_out_refused(&g_run.out, reason, detail));
    return rdchdiFinish(RDCHDI_EXIT_REFUSED);
}

int PASCAL WinMain(HINSTANCE hInstance, HINSTANCE hPrev, LPSTR lpszCmdLine,
                   int nCmdShow)
{
    OFSTRUCT of;
    int parsed;
    HWND hwnd;
    BOOL indexed;

    (void)hInstance;
    (void)hPrev;
    (void)nCmdShow;

    parsed = di_parse(lpszCmdLine, rdchdiReadJob(lpszCmdLine), RDCH_BUILD,
                      &g_cmd);
    if (parsed == DI_PARSE_NOFILE) {
        return RDCHDI_EXIT_NOFILE;
    }

    /*
     * Truncated and rewritten, and shared with Setup, which reads it while
     * the job runs. OpenFile ignores the sharing mode when it creates a
     * file, so the file is created (or truncated) first, closed, and opened
     * again for writing with OF_SHARE_DENY_NONE.
     */
    g_run.bad = 0;
    di_out_init(&g_run.out);
    g_run.file = OpenFile(g_cmd.result, &of, OF_CREATE | OF_WRITE);
    if (g_run.file == HFILE_ERROR) {
        return RDCHDI_EXIT_NOFILE;
    }
    _lclose(g_run.file);
    g_run.file = OpenFile(g_cmd.result, &of, OF_WRITE | OF_SHARE_DENY_NONE);
    if (g_run.file == HFILE_ERROR) {
        return RDCHDI_EXIT_NOFILE;
    }

    di_emit(&g_run, di_out_header(&g_run.out, RDCH_BUILD));
    if (parsed == DI_PARSE_VERSION) {
        return rdchdiRefuse("version", NULL);
    }
    if (parsed != DI_PARSE_OK) {
        return rdchdiRefuse("command", g_cmd.why);
    }

    /*
     * On these systems the 16-bit and 32-bit window handle spaces are one,
     * so Setup's window is a window here; a number that names none is a
     * malformed job, refused before the JOB line as every other one is
     * (rdc-usb-windows design record 27 section 4.4).
     */
    hwnd = (HWND)(UINT)g_cmd.hwnd;
    if (hwnd != NULL && !IsWindow(hwnd)) {
        return rdchdiRefuse("command", "hwnd");
    }
    di_emit(&g_run, di_out_job(&g_run.out, &g_cmd));

    if ((LOWORD(GetVersion()) & 0xFFFFU) != RDCHDI_WIN16_VERSION ||
        !di_sys_version_number(g_version_number, sizeof g_version_number) ||
        !di_system_supported(g_version_number)) {
        return rdchdiRefuse("system",
                            g_version_number[0] != '\0' ? g_version_number : "-");
    }
    g_run.win95 = di_system_95(g_version_number);

    switch (g_cmd.job) {
    case DI_JOB_INSTALL:
        di_sys_install(&g_run, &g_cmd, hwnd);
        break;
    case DI_JOB_REMOVE:
        di_sys_remove(&g_run, &g_cmd, hwnd);
        break;
    case DI_JOB_SECTION:
        di_sys_section(&g_run, &g_cmd, hwnd);
        break;
    case DI_JOB_INDEX:
        if (g_run.win95) {
            return rdchdiRefuse("system", g_version_number);
        }
        /* Microsoft KB 324409, BLDDRV.cpp: refresh after pre-copying the INFs. */
        indexed = DiBuildDriverIndex(FALSE);
        di_emit(&g_run, di_out_result_text(&g_run.out,
                                           indexed ? DI_V_INDEXED : DI_V_FAILED,
                                           NULL));
        break;
    default:
        di_emit(&g_run, di_out_result_text(&g_run.out, DI_V_PROBED, NULL));
        break;
    }
    return rdchdiFinish(RDCHDI_EXIT_DONE);
}
