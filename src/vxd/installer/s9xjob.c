/* SPDX-License-Identifier: GPL-2.0-or-later */
/* Jobs for RDCHDI.EXE, the Win16 device-install helper (record 0033
   section 2): one job a run, the job file of rdc-usb-windows RDCUDI.EXE
   with the header RDCHDI-JOB 1 and the added section job. The END line of
   the result file, not the exit code, is the contract. Kept apart so the
   format can follow the helper's final contract without touching the
   engine. The Win32 layer puts its own result path on the RESULT line. */
#include "s9xeng.h"

#define RESULT_PLACEHOLDER "RDCHDI.OUT"

static void field(struct s9x_buf *b, const char *key, const char *value)
{
    s9x_buf_str(b, key);
    s9x_buf_add(b, " ", 1);
    s9x_buf_line(b, value);
}

/* Operands are single words in the job file; a blank would split one. */
static int word(const char *s)
{
    if (!s || !*s) return 0;
    for (; *s; s++)
        if ((unsigned char)*s <= ' ' || (unsigned char)*s > '~') return 0;
    return 1;
}

int s9x_job_text(struct s9x_buf *b, const char *job, const char *result_path,
                 const char *device, const char *inf, const char *section,
                 unsigned flags)
{
    int install = s9x_ieq(job, "install"), sec = s9x_ieq(job, "section");

    if (!result_path) result_path = RESULT_PLACEHOLDER;
    if ((install || s9x_ieq(job, "remove")) && !word(device)) return 0;
    if ((install || sec) && !word(inf)) return 0;
    if (sec && !word(section)) return 0;
    if (section && *section && !word(section)) return 0;
    s9x_buf_line(b, "RDCHDI-JOB 1");
    field(b, "JOB", job);
    field(b, "RESULT", result_path);
    field(b, "HWND", "0");
    if (!sec && device) field(b, "DEVICE", device);
    if (install || sec) field(b, "INF", inf);
    if ((install || sec) && section && *section) field(b, "SECTION", section);
    /* The section job takes nocopy alone: Setup places the files itself
       by the whose-file rules, so the INF's CopyFiles must not replace a
       newer file Setup kept (record 0033 section 6.1 step 5). */
    if (sec) flags &= S9X_JOB_NOCOPY;
    if (install && (flags & S9X_JOB_PICK)) field(b, "CLASSID", S9X_PICK_ID);
    if (install && (flags & S9X_JOB_SCREEN)) field(b, "CLASSID", S9X_SCREEN_ID);
    flags &= ~(S9X_JOB_PICK | S9X_JOB_SCREEN);
    if ((install || sec) && flags) {
        s9x_buf_str(b, "FLAGS");
        if (flags & S9X_JOB_NOCOPY) s9x_buf_str(b, " nocopy");
        if (flags & S9X_JOB_QUIET) s9x_buf_str(b, " quiet");
        if (flags & S9X_JOB_RESTART) s9x_buf_str(b, " nocm");
        s9x_buf_add(b, "\r\n", 2);
    }
    s9x_buf_line(b, "END");
    return !b->failed;
}

/* 1 when every component after "X:\" is an 8.3 name of the characters
   a short name may hold: the helper takes no other path (record 0033
   section 2; the Win32 layer checks its own job and result paths the
   same way). */
static int short_ok(const char *p)
{
    unsigned base = 0, ext = 0;
    int dot = 0;
    char c = s9x_upper(p[0]);

    if (c < 'A' || c > 'Z' || p[1] != ':' || p[2] != '\\') return 0;
    for (p += 3; *p; p++) {
        c = *p;
        if (c == '\\') {
            if (base == 0 || (dot && ext == 0)) return 0;
            base = ext = 0;
            dot = 0;
        } else if (c == '.') {
            if (dot || base == 0) return 0;
            dot = 1;
        } else if ((unsigned char)c <= ' ' || (unsigned char)c > '~' || c == '"' || c == '*' ||
                   c == '?' || c == '/' || c == ':' || c == '<' || c == '>' || c == '|' ||
                   c == '+' || c == ',' || c == ';' || c == '=' || c == '[' || c == ']') {
            return 0;
        } else if (dot) {
            if (++ext > 3) return 0;
        } else if (++base > 8) {
            return 0;
        }
    }
    return base != 0 && !(dot && ext == 0);
}

static unsigned long dec(const char *p, unsigned long n, int *ok)
{
    unsigned long v = 0, i;
    *ok = n > 0 && n < 9;
    for (i = 0; i < n; i++) {
        if (p[i] < '0' || p[i] > '9') *ok = 0;
        v = v * 10 + (unsigned long)(p[i] - '0');
    }
    return v;
}

int s9x_job_parse(const char *text, struct s9x_jobres *r)
{
    unsigned long off = 0, len = s9x_len(text), lines = 0;
    int have = 0;

    r->verdict[0] = r->detail[0] = 0;
    r->complete = 0;
    while (off < len) {
        unsigned long s = off, e;
        struct s9x_span l;
        while (off < len && text[off] != '\n') off++;
        e = off;
        if (off < len) off++;
        l = s9x_trim(text + s, e - s);
        if (l.n && l.p[l.n - 1] == '\r') l = s9x_trim(l.p, l.n - 1);
        if (!l.n) continue;
        if (l.n > 4 && s9x_ieqn(l.p, "END ", 4)) {
            int ok;
            unsigned long n = dec(l.p + 4, l.n - 4, &ok);
            r->complete = ok && n == lines && have;
            return r->complete ? S9X_OK : S9X_FAIL;
        }
        lines++;
        if (l.n > 7 && s9x_ieqn(l.p, "RESULT ", 7)) {
            unsigned long i = 7, w;
            for (w = i; w < l.n && l.p[w] != ' '; w++) {}
            if (w - i >= sizeof(r->verdict)) return S9X_FAIL;
            s9x_mcopy(r->verdict, l.p + i, w - i);
            r->verdict[w - i] = 0;
            if (w < l.n) {
                struct s9x_span d = s9x_trim(l.p + w, l.n - w);
                unsigned long n = d.n < sizeof(r->detail) - 1 ? d.n : sizeof(r->detail) - 1;
                s9x_mcopy(r->detail, d.p, n);
                r->detail[n] = 0;
            }
            have = 1;
        }
    }
    return S9X_FAIL;
}

int s9x_job_run(const struct s9x_sys *sys, const char *helper_dir, const char *job,
                const char *device, const char *inf, const char *section,
                unsigned flags, struct s9x_jobres *r)
{
    struct s9x_buf b;
    char *result, brief[S9X_PATH];
    unsigned size = 8192;
    int rc;

    r->verdict[0] = r->detail[0] = 0;
    r->complete = 0;
    /* A Windows or kit folder may have a long name; the job carries the
       INF's short form, and a job no short form fits is not started. */
    if (inf && *inf) {
        rc = sys->short_path ? sys->short_path(sys->ctx, inf, brief, sizeof(brief)) : S9X_FAIL;
        if (rc != S9X_OK || !short_ok(brief)) {
            s9x_log(sys, "Helper job not started: the INF path has no 8.3 form: ", inf, 0);
            return S9X_FAIL;
        }
        inf = brief;
    }
    s9x_buf_init(&b, sys);
    if (!s9x_job_text(&b, job, 0, device, inf, section, flags)) {
        s9x_buf_free(&b);
        return S9X_FAIL;
    }
    result = s9x_alloc(sys, size);
    if (!result) {
        s9x_buf_free(&b);
        return S9X_FAIL;
    }
    s9x_log(sys, "Helper job: ", job, device ? device : (section ? section : ""));
    rc = sys->helper(sys->ctx, helper_dir, b.data, result, size);
    s9x_buf_free(&b);
    if (rc == S9X_OK) {
        result[size - 1] = 0;
        rc = s9x_job_parse(result, r);
    } else if (rc != S9X_PENDING) {
        rc = S9X_FAIL;
    }
    s9x_free(sys, result);
    /* S9X_PENDING goes back as it is: the caller must not roll back or
       go on while the helper may still run (s9xsys.h). */
    s9x_log(sys, "Helper result: ", rc == S9X_OK ? r->verdict :
            rc == S9X_PENDING ? "unresolved (still running)" : "none", r->detail);
    /* The device as it is bound now. */
    if (rc == S9X_OK && device) {
        struct s9x_dev d;
        static const struct s9x_dev none = { 0 };
        d = none;
        if (s9x_dev_reread(sys, device, &d) == S9X_OK) {
            const char *driver = d.infpath && d.infpath[0] ? d.infpath : d.devloader;
            char line[S9X_PATH];
            s9x_copy(line, sizeof(line), device);
            s9x_copy(line + s9x_len(line), (unsigned)(sizeof(line) - s9x_len(line)), ": driver ");
            s9x_copy(line + s9x_len(line), (unsigned)(sizeof(line) - s9x_len(line)),
                     driver && driver[0] ? s9x_base(driver) : "none");
            s9x_logf(sys, "Device: ", line, 0);
            s9x_dev_free(sys, &d);
        }
    }
    return rc;
}

int s9x_job_installed(const struct s9x_jobres *r, int *restart)
{
    if (s9x_ieq(r->verdict, "installed-restart")) {
        *restart = 1;
        return 1;
    }
    return s9x_ieq(r->verdict, "installed");
}

int s9x_job_removed(const struct s9x_jobres *r, int *restart)
{
    if (s9x_ieq(r->verdict, "removed-restart")) {
        *restart = 1;
        return 1;
    }
    return s9x_ieq(r->verdict, "removed");
}
