/* INI line storage and editing shared by Windows setup and the host test. */
#ifndef SETUPINI_H
#define SETUPINI_H

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define MAXL  4000          /* lines per text file */
#define VMAX  1024          /* INI value buffer */

typedef struct {
    char *l[MAXL];
    int n;
} TEXT;

#define SP(c) isspace((unsigned char)(c))

static char *skipws(const char *s)
{
    while (*s && SP(*s))
        s++;
    return (char *)s;
}

static void rtrim(char *s)
{
    int n = strlen(s);
    while (n && SP(s[n - 1]))
        s[--n] = 0;
}

static int is_section(const char *ln)
{
    return *skipws(ln) == '[';
}

static TEXT *t_new(void)
{
    TEXT *t = calloc(1, sizeof(TEXT));
    if (!t) {
        printf("Out of memory.\n");
        exit(3);
    }
    return t;
}

static void t_free(TEXT *t)
{
    int i;
    for (i = 0; i < t->n; i++)
        free(t->l[i]);
    free(t);
}

static char *dupstr(const char *s)
{
    char *p = malloc(strlen(s) + 1);
    if (!p) {
        printf("Out of memory.\n");
        exit(3);
    }
    return strcpy(p, s);
}

static int t_write(const TEXT *t, FILE *f)
{
    int i, bad = 0;

    for (i = 0; i < t->n; i++) {
        if (fputs(t->l[i], f) == EOF || fputs("\r\n", f) == EOF) {
            bad = 1;
            break;
        }
    }
    if (fflush(f))
        bad = 1;
    if (fclose(f))
        bad = 1;
    return bad ? -1 : 0;
}

/* prev must be unused. Return -2 if the original could only be kept at prev. */
static int t_replace(const char *path, const char *tmp, const char *prev, int had)
{
    int result = -1;

    if (!had || !rename(path, prev)) {
        if (!rename(tmp, path)) {
            if (had)
                remove(prev);
            return 0;
        }
        if (had && rename(prev, path))
            result = -2;
    }
    remove(tmp);
    return result;
}

static int t_ins(TEXT *t, int at, const char *s)
{
    if (t->n >= MAXL)
        return -1;
    memmove(&t->l[at + 1], &t->l[at], (t->n - at) * sizeof(char *));
    t->l[at] = dupstr(s);
    t->n++;
    return 0;
}

static void t_set(TEXT *t, int at, const char *s)
{
    free(t->l[at]);
    t->l[at] = dupstr(s);
}

static void t_del(TEXT *t, int at)
{
    free(t->l[at]);
    memmove(&t->l[at], &t->l[at + 1], (t->n - at - 1) * sizeof(char *));
    t->n--;
}

/* index of the [sec] header, -1 if missing */
static int ini_sec(TEXT *t, const char *sec)
{
    char name[64];
    int i, n;
    const char *p, *q;
    for (i = 0; i < t->n; i++) {
        p = skipws(t->l[i]);
        if (*p != '[')
            continue;
        p = skipws(p + 1);
        q = strchr(p, ']');
        if (!q)
            continue;
        n = q - p;
        if (n > 63)
            continue;
        memcpy(name, p, n);
        name[n] = 0;
        rtrim(name);
        if (!stricmp(name, sec))
            return i;
    }
    return -1;
}

static int ini_end(TEXT *t, int h)
{
    int e = h + 1;
    while (e < t->n && !is_section(t->l[e]))
        e++;
    return e;
}

static int ios_safelist_remove(TEXT *t)
{
    static const char name[] = "platdrv.sys";
    int h = ini_sec(t, "SafeList"), i, before = t->n;
    const char *p;

    if (h < 0)
        return 0;
    for (i = ini_end(t, h) - 1; i > h; i--) {
        p = skipws(t->l[i]);
        if (!strnicmp(p, name, sizeof(name) - 1)) {
            p = skipws(p + sizeof(name) - 1);
            if (!*p || *p == ';')
                t_del(t, i);
        }
    }
    return t->n != before;
}

/* line index of key in [sec] (-1 missing, -2 value too long); value into val */
static int ini_find(TEXT *t, const char *sec, const char *key, char *val)
{
    char k[64];
    int h, e, j, n;
    const char *p, *eq;

    h = ini_sec(t, sec);
    if (h < 0)
        return -1;
    e = ini_end(t, h);
    for (j = h + 1; j < e; j++) {
        p = skipws(t->l[j]);
        if (*p == ';')
            continue;
        eq = strchr(p, '=');
        if (!eq)
            continue;
        n = eq - p;
        if (n > 63)
            continue;
        memcpy(k, p, n);
        k[n] = 0;
        rtrim(k);
        if (stricmp(k, key))
            continue;
        p = skipws(eq + 1);
        if (strlen(p) >= VMAX)
            return -2;
        if (val) {
            strcpy(val, p);
            rtrim(val);
        }
        return j;
    }
    return -1;
}

static void ini_set(TEXT *t, const char *sec, const char *key, const char *val)
{
    static char line[VMAX + 80];
    int h, e, j;

    sprintf(line, "%s=%s", key, val);
    j = ini_find(t, sec, key, NULL);
    if (j >= 0) {
        t_set(t, j, line);
        return;
    }
    h = ini_sec(t, sec);
    if (h < 0) {
        if (t->n && *skipws(t->l[t->n - 1]))
            t_ins(t, t->n, "");
        sprintf(line, "[%s]", sec);
        t_ins(t, t->n, line);
        h = t->n - 1;
        sprintf(line, "%s=%s", key, val);
    }
    e = ini_end(t, h);
    while (e - 1 > h && !*skipws(t->l[e - 1]))
        e--;
    t_ins(t, e, line);
}

#endif
