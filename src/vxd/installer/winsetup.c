/*
 * winsetup.c - installer and uninstaller for the PLAT host (DOS)
 *
 * One source, two programs: PLATINST.EXE and PLATUNIN.EXE (the uninstaller
 * is built with -DUNINST).
 *
 * The installer copies the package to a directory (default: the Windows directory),
 * adds DEVICE=...\PLATDRV.SYS to CONFIG.SYS after the memory managers (/DOS on
 * Windows 95/98, never on ME) and sets up PLATMOU.DRV and PLATWHL.EXE in
 * SYSTEM.INI / WIN.INI; on Windows 1.x/2.x PLATMO12.DRV is linked into
 * WIN100.BIN / WIN200.BIN as the MOUSE module, and on Windows 95/98/ME the files
 * go to SYSTEM and INF and the INFs install the drivers.
 * Every edited file is saved first as *.WNP. The uninstaller reverses all of it
 * and refuses to run inside Windows, as does the installer.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include <errno.h>
#include <dos.h>
#include <direct.h>
#include <io.h>
#include <process.h>
#include <conio.h>
#include "platid.h"
#include "winfix.h"
#include "setupini.h"

#define PKG      "PLAT"
#define SYSFILE  "PLATDRV.SYS"
#define BAKEXT   "WNP"
#define INSTEXE  "PLATINST.EXE"
#define UNINEXE  "PLATUNIN.EXE"
#define SAVESEC  "PLATDRV"      /* SYSTEM.INI section that keeps the old mouse.drv value */

#define MOUSEDESC "PLAT PS/2 mouse with wheel"
#define DEFMOUSE  "mouse.drv"
#define DEFDESC   "Microsoft, or IBM PS/2"

#define LMAX  2048          /* characters per line */
#define PMAX  128           /* path buffer */

/* the files of the package; 'need' marks the ones the installer cannot do without */
static const struct { const char *name; int need; } pkgfiles[] = {
    { "PLATDRV.SYS", 1 }, { "PLATCORE.BIN", 1 }, { "PLAT.386", 1 },
    { "PLATMOU.DRV", 1 }, { "PLATMO12.DRV", 0 }, { "PLATWHL.EXE", 1 },
    { "PLAT.VXD", 0 }, { "PLATDEV.INF", 0 },
    { "PLATMOU.INF", 0 }, { "WIN4G.VXD", 0 },
    { "OEMSETUP.INF", 0 },
    { "PLATINST.EXE", 0 }, { "PLATUNIN.EXE", 1 },
    { NULL, 0 }
};

static char bootdrv = 'C';
static int warnings;

/* ---------------------------------------------------------------- strings */

static void strip_slash(char *p)
{
    int n = strlen(p);
    if (n > 3 && p[n - 1] == '\\')
        p[n - 1] = 0;
}

static void join(char *out, const char *dir, const char *name)
{
    int n = strlen(dir);
    if (n && dir[n - 1] == '\\')
        sprintf(out, "%s%s", dir, name);
    else
        sprintf(out, "%s\\%s", dir, name);
}

static void dir_of(char *out, const char *path)
{
    int n;
    strcpy(out, path);
    n = base(out) - out;
    out[n] = 0;
    if (n > 3 && out[n - 1] == '\\')
        out[n - 1] = 0;
}

static void warn(const char *msg, const char *arg)
{
    printf("  WARNING: ");
    printf(msg, arg);
    printf("\n");
    warnings++;
}

/* ---------------------------------------------------------------- DOS */

static int exists(const char *path)
{
    unsigned a;
    return _dos_getfileattr(path, &a) == 0 && !(a & _A_SUBDIR);
}

#ifndef UNINST
static int isdir(const char *path)
{
    unsigned a;
    if (strlen(path) == 2 && path[1] == ':')
        return 1;
    if (strlen(path) == 3 && path[2] == '\\')
        return 1;
    return _dos_getfileattr(path, &a) == 0 && (a & _A_SUBDIR);
}

/* a file of the package: in the installer's directory, else in the directories of the other
   systems next to it (the package's bin\DOS, bin\WIN3X and bin\WIN9X) */
static void pkg_file(char *out, const char *src, const char *name)
{
    static const char *const sib[] = { "DOS", "WIN3X", "WIN9X" };
    char up[PMAX], d[PMAX];
    int i;
    join(out, src, name);
    if (exists(out) || isdir(out))
        return;
    dir_of(up, src);
    if (!stricmp(up, src))
        return;
    for (i = 0; i < 3; i++) {
        join(d, up, sib[i]);
        join(out, d, name);
        if (exists(out) || isdir(out))
            return;
    }
    join(out, src, name);
}
#endif

/* canonical upper-case full path (INT 21h AH=60h); the path need not exist */
static int truename(const char *in, char *out)
{
    union REGS r;
    struct SREGS s;
    char buf[PMAX];
    segread(&s);
    r.h.ah = 0x60;
    s.ds = FP_SEG((void __far *)in);
    r.x.si = FP_OFF((void __far *)in);
    s.es = FP_SEG((void __far *)buf);
    r.x.di = FP_OFF((void __far *)buf);
    intdosx(&r, &r, &s);
    if (r.x.cflag)
        return -1;
    strcpy(out, buf);
    strip_slash(out);
    return 0;
}

/* writes the dirty DOS buffers and the SMARTDRV cache, so that the changes survive a
   reset or power-off right after setup */
static void flush_disks(void)
{
    union REGS r;
    r.x.ax = 0x4A10;
    r.x.bx = 0x0001;
    int86(0x2F, &r, &r);
    r.h.ah = 0x0D;
    int86(0x21, &r, &r);
}

static char boot_drive(void)
{
    union REGS r;
    r.x.ax = 0x3305;
    intdos(&r, &r);
    if (r.h.al == 0xFF || r.h.dl < 1 || r.h.dl > 26)
        return 'C';
    return (char)('A' + r.h.dl - 1);
}

/* Windows (enhanced, standard or real mode) or a task switcher is running */
static int win9x_box;           /* running in a DOS box of Windows 95/98/ME */
#ifndef UNINST
static int dosdrv;              /* /DOS: the DOS driver in CONFIG.SYS of MS-DOS 7 too */
#endif

/* critical errors (sharing violation on a driver file Windows has open) fail the call
   instead of asking Abort, Retry, Fail */
static int __far critical_error(unsigned deverr, unsigned errcode, unsigned __far *devhdr)
{
    (void)deverr; (void)errcode; (void)devhdr;
    _hardresume(_HARDERR_FAIL);
    return _HARDERR_FAIL;
}

static int windows_running(void)
{
    union REGS r;
    r.x.ax = 0x1600;
    int86(0x2F, &r, &r);
    if (r.h.al != 0x00 && r.h.al != 0x80) {
        /* Windows 95/98/ME: the files only get copied, the drivers are installed from Device
           Manager; a DOS box is good enough (Windows ME has nothing else) */
        if (r.h.al >= 4 && r.h.al < 0x80) {
            win9x_box = 1;
            return 0;
        }
        return 1;
    }
    r.x.ax = 0x4680;
    int86(0x2F, &r, &r);
    return r.x.ax == 0;
}

#if !defined(UNINST)
/* MS-DOS 7.x: the DOS of Windows 95/98 (Windows ME has no CONFIG.SYS at all) */
static int dos7(void)
{
    union REGS r;
    r.h.ah = 0x30;
    r.h.al = 0;
    int86(0x21, &r, &r);
    return r.h.al >= 7;
}

/* Windows 95/98/ME installed: MS-DOS 7 / 8 whose MSDOS.SYS names a Windows directory with
   SYSTEM\VMM32.VXD in it. Plain MS-DOS 7.x / 8.0 (with or without Windows 3.x) and FreeDOS:
   the DOS drivers go to CONFIG.SYS like on MS-DOS 6. */
static int win9x_installed(void)
{
    static int known = -1;
    union REGS r;
    char f[16], line[160], vmm[200];
    FILE *fp;
    if (known >= 0) return known;
    known = 0;
    if (win9x_box) return known = 1;
    if (!dos7()) return 0;
    r.x.ax = 0x3000;
    int86(0x21, &r, &r);
    if (r.h.bh == 0xFD) return 0;                   /* FreeDOS */
    r.x.ax = 0x3305;
    int86(0x21, &r, &r);
    sprintf(f, "%c:\\MSDOS.SYS", 'A' + r.h.dl - 1);
    fp = fopen(f, "r");
    if (!fp) return 0;
    while (fgets(line, sizeof(line), fp)) {
        char *p = line, *e;
        while (*p == ' ' || *p == '\t') p++;
        if (strnicmp(p, "WinDir", 6)) continue;
        p += 6;
        while (*p == ' ' || *p == '\t') p++;
        if (*p++ != '=') continue;
        while (*p == ' ' || *p == '\t') p++;
        for (e = p; *e && *e != '\r' && *e != '\n' && *e != ' '; e++) ;
        *e = 0;
        if (!*p || strlen(p) > 150) continue;
        sprintf(vmm, "%s%sSYSTEM\\VMM32.VXD", p, p[strlen(p) - 1] == '\\' ? "" : "\\");
        if (exists(vmm)) known = 1;
        break;
    }
    fclose(fp);
    return known;
}
#endif

#if !defined(UNINST)
static int make_dir(const char *d)
{
    char tmp[PMAX];
    char *p;
    strcpy(tmp, d);
    for (p = tmp + 3; *p; p++) {
        if (*p == '\\') {
            *p = 0;
            mkdir(tmp);
            *p = '\\';
        }
    }
    mkdir(tmp);
    return isdir(tmp) ? 0 : -1;
}

#endif
static int copy_file(const char *src, const char *dst)
{
    static char buf[8192];
    FILE *i, *o;
    size_t n;
    unsigned d, t;
    int bad = 0;

    i = fopen(src, "rb");
    if (!i)
        return -1;
    _dos_setfileattr(dst, _A_NORMAL);
    o = fopen(dst, "wb");
    if (!o) {
        fclose(i);
        return -1;
    }
    while ((n = fread(buf, 1, sizeof(buf), i)) > 0)
        if (fwrite(buf, 1, n, o) != n) {
            bad = 1;
            break;
        }
    if (ferror(i))
        bad = 1;
    if (fflush(o))
        bad = 1;
    if (!_dos_getftime(fileno(i), &d, &t))
        _dos_setftime(fileno(o), d, t);
    fclose(i);
    if (fclose(o))
        bad = 1;
    if (bad)
        remove(dst);
    return bad ? -1 : 0;
}

static int del_file(const char *path)
{
    if (!exists(path))
        return 1;
    _dos_setfileattr(path, _A_NORMAL);
    return remove(path) ? -1 : 0;
}

/* ---------------------------------------------------------------- text files */

/* 0 = loaded, 1 = file does not exist, -1 = error */
static int t_load(TEXT *t, const char *path)
{
    static char line[LMAX];
    FILE *f;
    int c, n = 0;

    f = fopen(path, "rb");
    if (!f)
        return exists(path) ? -1 : 1;
    for (;;) {
        c = getc(f);
        if (c == EOF || c == 0x1A || c == '\n') {
            if (c == '\n' || n) {
                line[n] = 0;
                if (t->n >= MAXL) {
                    fclose(f);
                    return -1;
                }
                t->l[t->n++] = dupstr(line);
            }
            n = 0;
            if (c != '\n')
                break;
        } else if (c != '\r') {
            if (n >= LMAX - 1) {
                fclose(f);
                return -1;
            }
            line[n++] = (char)c;
        }
    }
    fclose(f);
    return 0;
}

static void with_ext(char *out, const char *path, const char *ext)
{
    char *dot;
    strcpy(out, path);
    dot = strrchr(out, '.');
    if (!dot || dot < base(out))
        dot = out + strlen(out);
    sprintf(dot, ".%s", ext);
}

/* writes path via a temporary file; the original is kept once as .WNP */
static int t_save_text(TEXT *t, const char *path, int quiet)
{
    char tmp[PMAX], bak[PMAX], prev[PMAX];
    unsigned attr = _A_NORMAL, prev_attr;
    FILE *f;
    int had, result;

    with_ext(tmp, path, "$$$");
    with_ext(bak, path, BAKEXT);
    with_ext(prev, path, "~IN");
    /* Keep any original left here by an earlier failed rollback. */
    if (!_dos_getfileattr(prev, &prev_attr)) {
        if (!quiet) printf("  Cannot replace %s while %s exists\n", path, prev);
        return -1;
    }
    had = exists(path);
    if (had) {
        _dos_getfileattr(path, &attr);
        /* the first backup is the original file; later runs keep it */
        if (!exists(bak) && copy_file(path, bak)) {
            if (!quiet) printf("  Cannot write backup %s\n", bak);
            return -1;
        }
    }
    f = fopen(tmp, "wb");
    if (!f) {
        if (!quiet) printf("  Cannot create %s\n", tmp);
        return -1;
    }
    if (t_write(t, f)) {
        remove(tmp);
        if (!quiet) printf("  Cannot write %s (disk full?)\n", tmp);
        return -1;
    }
    if (had)
        _dos_setfileattr(path, _A_NORMAL);
    result = t_replace(path, tmp, prev, had);
    if (had || !result)
        _dos_setfileattr(result == -2 ? prev : path,
                         attr & (_A_RDONLY | _A_HIDDEN | _A_SYSTEM | _A_ARCH));
    if (result) {
        if (!quiet) {
            if (result == -2)
                printf("  Cannot replace %s. The original was kept in %s.\n", path, prev);
            else
                printf("  Cannot replace %s\n", path);
        }
        return result;
    }
    if (!quiet) {
        if (had)
            printf("  %s updated (original: %s)\n", path, bak);
        else
            printf("  %s created\n", path);
    }
    return 0;
}

static int t_save(TEXT *t, const char *path)
{
    return t_save_text(t, path, 0);
}

/* ---------------------------------------------------------------- CONFIG.SYS */

/*
 * 1 if the line loads driver 'name' with DEVICE= or DEVICEHIGH=. The path of
 * the driver and the options after it are returned when the buffers are given.
 */
static int dev_line(const char *ln, const char *name, char *path, char *opts)
{
    char key[16];
    char tok[PMAX];
    const char *p = skipws(ln);
    const char *s;
    int k = 0, n;

    while (*p && *p != '=' && !SP(*p) && k < 15)
        key[k++] = (char)toupper((unsigned char)*p++);
    key[k] = 0;
    if (k && key[k - 1] == '?')
        key[--k] = 0;
    if (strcmp(key, "DEVICE") && strcmp(key, "DEVICEHIGH"))
        return 0;
    p = skipws(p);
    if (*p != '=')
        return 0;
    p++;
    for (;;) {
        p = skipws(p);
        if (!*p)
            return 0;
        s = p;
        while (*p && !SP(*p))
            p++;
        n = p - s;
        if (*s == '/' || memchr(s, '=', n))
            continue;       /* DEVICEHIGH /L:... or SIZE=... */
        if (n >= PMAX)
            return 0;
        memcpy(tok, s, n);
        tok[n] = 0;
        if (name && stricmp(base(tok), name))
            return 0;
        if (path)
            strcpy(path, tok);
        if (opts) {
            strncpy(opts, skipws(p), 255);
            opts[255] = 0;
            rtrim(opts);
        }
        return 1;
    }
}

#ifndef UNINST
/* drivers that PLATDRV.SYS must follow: XMS and memory managers */
static int is_anchor(const char *ln)
{
    static const char *const after[] = {
        "HIMEM.SYS", "HIMEMX.EXE", "HIMEMX.SYS", "EMM386.EXE", "JEMM386.EXE",
        "JEMMEX.EXE", "QEMM386.SYS", "386MAX.SYS",
        NULL
    };
    int i;
    for (i = 0; after[i]; i++)
        if (dev_line(ln, after[i], NULL, NULL))
            return 1;
    return 0;
}

static int cfg_install(const char *cfg, const char *dir, const char *uopts)
{
    TEXT *t = t_new();
    char opts[256] = "";
    char o[256];
    char line[PMAX + 300];
    int i, j, e, a, ins, old = 0, added = 0, r;

    printf("Updating %s\n", cfg);
    r = t_load(t, cfg);
    if (r < 0) {
        printf("  Cannot read %s\n", cfg);
        t_free(t);
        return -1;
    }
    for (i = 0; i < t->n;) {
        if (dev_line(t->l[i], SYSFILE, NULL, o)) {
            if (!old)
                strcpy(opts, o);
            old++;
            t_del(t, i);
        } else
            i++;
    }
    if (uopts)
        strcpy(opts, uopts);
    sprintf(line, "DEVICE=%s\\%s%s%s", dir, SYSFILE, *opts ? " " : "", opts);
    if (old)
        printf("  replacing the existing %s line%s\n", SYSFILE, old > 1 ? "s" : "");

    /* every block of a multi-configuration CONFIG.SYS gets its own line */
    for (i = 0; i < t->n; i = e) {
        e = i + 1;
        while (e < t->n && !is_section(t->l[e]))
            e++;
        a = -1;
        for (j = i; j < e; j++)
            if (is_anchor(t->l[j]))
                a = j;
        if (a < 0)
            continue;
        /* Load after other DEVICE lines so PLATDRV can detect WINUSB at INIT. */
        for (j = a + 1; j < e; j++)
            if (dev_line(t->l[j], NULL, NULL, NULL))
                a = j;
        ins = a + 1;
        if (t_ins(t, ins, line)) {
            printf("  %s is too long\n", cfg);
            t_free(t);
            return -1;
        }
        added++;
        e++;
    }
    if (!added) {
        /* MS-DOS 7 loads HIMEM.SYS by itself, but only after the CONFIG.SYS drivers */
        const char *wb = getenv("winbootdir");
        char hm[PMAX + 16];
        if (dos7() && wb && strlen(wb) < PMAX) {
            sprintf(hm, "%s\\HIMEM.SYS", wb);
            if (exists(hm)) {
                sprintf(hm, "DEVICE=%s\\HIMEM.SYS", wb);
                t_ins(t, 0, hm);
                printf("  %s (before %s)\n", hm, SYSFILE);
                t_ins(t, 1, line);
                added++;
            }
        }
        if (!added) {
            warn("no HIMEM.SYS line found; %s needs an XMS driver loaded before it", SYSFILE);
            t_ins(t, t->n, line);
        }
    }
    printf("  %s\n", line);
    r = t_save(t, cfg);
    t_free(t);
    return r;
}
#else
/* removes every line that loads the driver; returns its directory in dir */
/* the directory CONFIG.SYS loads the driver from (nothing changed); "" if it does not */
static void cfg_find(const char *cfg, char *dir)
{
    TEXT *t = t_new();
    char path[PMAX], full[PMAX];
    int i;
    dir[0] = 0;
    if (t_load(t, cfg) >= 0)
        for (i = 0; i < t->n; i++)
            if (dev_line(t->l[i], SYSFILE, path, NULL)) {
                if (truename(path, full))
                    strcpy(full, path);
                dir_of(dir, full);
                break;
            }
    t_free(t);
}

static int cfg_remove(const char *cfg, char *dir)
{
    TEXT *t = t_new();
    char path[PMAX];
    int i, n = 0, r;

    printf("Updating %s\n", cfg);
    r = t_load(t, cfg);
    if (r < 0) {                /* no CONFIG.SYS at all (1) is fine */
        printf("  Cannot read %s\n", cfg);
        t_free(t);
        return -1;
    }
    for (i = 0; i < t->n;) {
        if (dev_line(t->l[i], SYSFILE, path, NULL)) {
            printf("  removing: %s\n", t->l[i]);
            if (!n && !dir[0]) {
                char full[PMAX];
                if (truename(path, full))
                    strcpy(full, path);
                dir_of(dir, full);
            }
            n++;
            t_del(t, i);
        } else
            i++;
    }
    if (!n) {
        printf("  %s is not loaded from %s\n", SYSFILE, cfg);
        t_free(t);
        return 0;
    }
    r = t_save(t, cfg);
    t_free(t);
    return r;
}
#endif

/* ---------------------------------------------------------------- Windows installations */

/* Windows 95/98/ME: what goes where. 11 = SYSTEM, 17 = INF */
struct w9xfile { const char *name; int where; };
static const struct w9xfile w9xfiles[] = {
    { "PLAT.VXD", 11 }, { "PLATMOU.DRV", 11 },
    { "PLATWHL.EXE", 11 }, { "PLATDEV.INF", 17 },
    { "PLATMOU.INF", 17 },
    { "WIN4G.VXD", 11 },
    { NULL, 0 }
};

static void w9x_path(char *out, const char *win, int where, const char *name)
{
    sprintf(out, "%s\\%s\\%s", win, where == 17 ? "INF" : "SYSTEM", name);
}

#define WV_1X   0x0100      /* Windows 1.0x */
#define WV_2X   0x0200      /* Windows 2.x */
#define WV_386  0x0201      /* Windows/386 2.x */
#define WV_30   0x0300
#define WV_31   0x030A
#define WV_95   0x0400      /* Windows 95, 98, ME: Plug and Play, drivers come from the INF files */
#define WV_98   0x040A
#define WV_ME   0x045A
#define MAXWIN  16
#define IS9X(w) ((w)->ver >= WV_95)

struct winst {
    char dir[PMAX];
    unsigned ver;
    char mme;               /* 3.0 with Multimedia Extensions */
    char wfw;               /* Windows for Workgroups 3.11 */
    char se;                /* Windows 98 Second Edition */
};

static struct winst wins[MAXWIN];
static int nwins;

static int in_dir(const char *dir, const char *name)
{
    char f[PMAX];
    if (strlen(dir) + strlen(name) + 2 > PMAX)
        return 0;
    join(f, dir, name);
    return exists(f);
}

/* NE header field "expected Windows version" of an executable, 0 if unknown */
static unsigned ne_version(const char *path)
{
    unsigned char h[0x40];
    unsigned ne, v = 0;
    FILE *fp = fopen(path, "rb");
    if (!fp)
        return 0;
    if (fread(h, 1, 0x40, fp) == 0x40 && h[0] == 'M' && h[1] == 'Z') {
        ne = h[0x3C] | (h[0x3D] << 8);
        if (fseek(fp, ne, SEEK_SET) == 0 && fread(h, 1, 0x40, fp) == 0x40 && h[0] == 'N' && h[1] == 'E')
            v = h[0x3E] | (h[0x3F] << 8);
    }
    fclose(fp);
    return v;
}

/* version (major << 8 | minor) of the VS_FIXEDFILEINFO in the version resource of a
   file, 0 if there is none: USER.EXE of Windows 98 and ME still says 4.0 in its NE header */
static unsigned fv_build;           /* build number of the last file_version */
static unsigned file_version(const char *path)
{
    static unsigned char b[4096 + 16];
    unsigned keep = 0, n, i, v = 0;
    FILE *fp = fopen(path, "rb");
    if (!fp)
        return 0;
    for (;;) {
        n = fread(b + keep, 1, 4096, fp);
        if (!n)
            break;
        n += keep;
        for (i = 0; i + 16 <= n; i++) {
            if (b[i] == 0xBD && b[i + 1] == 0x04 && b[i + 2] == 0xEF && b[i + 3] == 0xFE) {
                /* dwSignature, dwStrucVersion, dwFileVersionMS: major in the high word */
                unsigned major = b[i + 10] | (b[i + 11] << 8), minor = b[i + 8] | (b[i + 9] << 8);
                if (major && major < 16 && minor < 256) {
                    v = (major << 8) | minor;
                    fv_build = b[i + 12] | (b[i + 13] << 8);
                }
                break;
            }
        }
        if (v || n < 16)
            break;
        keep = 15;
        memmove(b, b + n - keep, keep);
    }
    fclose(fp);
    return v;
}

/* the Windows version installed in 'dir'; 0 = none */
static int win_probe(const char *dir, struct winst *w)
{
    char f[PMAX];
    unsigned v;
    memset(w, 0, sizeof(*w));
    if (!in_dir(dir, "WIN.INI"))
        return 0;
    if (in_dir(dir, "SYSTEM.INI") && in_dir(dir, "WIN.COM")) {
        if (strlen(dir) + 20 > PMAX)
            return 0;
        sprintf(f, "%s\\SYSTEM\\USER.EXE", dir);
        fv_build = 0;
        v = file_version(f);
        if (v < 0x0300)
            v = ne_version(f);
        if (v == 0x0300) {
            w->ver = WV_30;
            sprintf(f, "%s\\SYSTEM\\MMSYSTEM.DLL", dir);
            w->mme = (char)exists(f);
        } else if (v >= 0x030A && v < 0x0400) {
            w->ver = WV_31;
            sprintf(f, "%s\\SYSTEM\\IFSMGR.386", dir);
            w->wfw = (char)exists(f);
        } else if (v >= 0x0400 && v < 0x040A) {
            w->ver = WV_95;
        } else if (v >= 0x040A && v < 0x045A) {
            w->ver = WV_98;
            w->se = (char)(fv_build >= 2222);
        } else if (v >= 0x045A && v < 0x0500) {
            w->ver = WV_ME;
        } else {
            return 0;
        }
    } else if (in_dir(dir, "WIN200.BIN")) {
        w->ver = in_dir(dir, "WIN386.EXE") ? WV_386 : WV_2X;
    } else if (in_dir(dir, "WIN100.BIN")) {
        w->ver = WV_1X;
    } else {
        return 0;
    }
    if (truename(dir, w->dir))
        strcpy(w->dir, dir);
    return w->ver;
}

static const char *win_name(const struct winst *w)
{
    switch (w->ver) {
    case WV_1X:  return "Windows 1.0x";
    case WV_2X:  return "Windows 2.x";
    case WV_386: return "Windows/386 2.x";
    case WV_30:  return w->mme ? "Windows 3.0 with Multimedia Extensions" : "Windows 3.0";
    case WV_31:  return w->wfw ? "Windows for Workgroups 3.11" : "Windows 3.1";
    case WV_95:  return "Windows 95";
    case WV_98:  return w->se ? "Windows 98 Second Edition" : "Windows 98";
    case WV_ME:  return "Windows ME";
    }
    return "Windows";
}

#ifndef UNINST
/* what this package does for a Windows version; 0 = not supported */
static int pkg_supports(const struct winst *w)
{
    return w->ver != 0;
}

#endif

static void win_add(const char *dir)
{
    struct winst w;
    int i;
    if (nwins >= MAXWIN || !win_probe(dir, &w))
        return;
    for (i = 0; i < nwins; i++)
        if (!stricmp(wins[i].dir, w.dir))
            return;
    wins[nwins++] = w;
}

/* directories up to two levels below the root of each local hard disk, and the PATH */
static void win_scan(void)
{
    struct find_t f1, f2;
    char d1[PMAX], d2[PMAX], pat[PMAX];
    const char *env = getenv("PATH"), *s;
    int drv, n;
    union REGS r;

    /* a DOS box of Windows 95/98/ME: that Windows, no drive scan (floppy units of the real
       mode mapper and network drives would be touched) */
    if (win9x_box) {
        s = getenv("windir");
        if (s && strlen(s) < PMAX) {
            strcpy(d1, s);
            strip_slash(d1);
            win_add(d1);
        }
        return;
    }
    for (drv = 3; drv <= 26; drv++) {
        r.x.ax = 0x4408;                    /* removable? (also tells if the drive exists) */
        r.h.bl = (unsigned char)drv;
        intdos(&r, &r);
        if (r.x.cflag || r.x.ax != 1)
            continue;
        r.x.ax = 0x4409;                    /* remote (network, CD-ROM) drives are skipped */
        r.h.bl = (unsigned char)drv;
        intdos(&r, &r);
        if (!r.x.cflag && (r.x.dx & 0x1000))
            continue;
        sprintf(d1, "%c:\\", 'A' + drv - 1);
        win_add(d1);
        sprintf(pat, "%c:\\*.*", 'A' + drv - 1);
        if (_dos_findfirst(pat, _A_SUBDIR | _A_HIDDEN | _A_SYSTEM, &f1))
            continue;
        do {
            if (!(f1.attrib & _A_SUBDIR) || f1.name[0] == '.')
                continue;
            sprintf(d1, "%c:\\%s", 'A' + drv - 1, f1.name);
            win_add(d1);
            sprintf(pat, "%s\\*.*", d1);
            if (_dos_findfirst(pat, _A_SUBDIR | _A_HIDDEN | _A_SYSTEM, &f2))
                continue;
            do {
                if (!(f2.attrib & _A_SUBDIR) || f2.name[0] == '.')
                    continue;
                sprintf(d2, "%s\\%s", d1, f2.name);
                win_add(d2);
            } while (!_dos_findnext(&f2));
        } while (!_dos_findnext(&f1));
    }
    while (env && *env) {
        s = env;
        while (*env && *env != ';')
            env++;
        n = env - s;
        if (*env)
            env++;
        if (n <= 0 || n >= PMAX - 16)
            continue;
        memcpy(d1, s, n);
        d1[n] = 0;
        rtrim(d1);
        strip_slash(d1);
        win_add(d1);
    }
}

#ifndef UNINST
/* /W:dir or the scan: fills wins[] with the supported installations; -1 on error */
static int win_select(const char *given, int verbose)
{
    struct winst w;
    int i, k = 0;
    if (given[0]) {
        if (!win_probe(given, &w)) {
            printf("No Windows installation in %s\n", given);
            return -1;
        }
        if (!pkg_supports(&w)) {
            printf("%s in %s is not supported by " PKG "\n", win_name(&w), w.dir);
            return -1;
        }
        wins[0] = w;
        nwins = 1;
    } else {
        win_scan();
        for (i = 0; i < nwins; i++)
            if (pkg_supports(&wins[i]))
                wins[k++] = wins[i];
        nwins = k;
    }
    if (verbose && nwins) {
        printf("Windows installations:\n");
        for (i = 0; i < nwins; i++)
            printf("  %-24s %s\n", wins[i].dir, win_name(&wins[i]));
        printf("\n");
    }
    return 0;
}

#endif

/* Y or N from the console; no console input (redirected): def */
static int ask_yes(const char *q, int def)
{
    char line[16];
    for (;;) {
        printf("%s (Y/N)? ", q);
        fflush(stdout);
        if (!fgets(line, sizeof(line), stdin)) {
            printf("\n");
            return def;
        }
        if (line[0] == 'y' || line[0] == 'Y') return 1;
        if (line[0] == 'n' || line[0] == 'N') return 0;
    }
}

/* The Windows installations found, numbered: the user picks the ones to set up ("1",
   "1,3", "A" all, "0" none). wins[] keeps the chosen ones; their count is returned. */
static int win_choose(void)
{
    char line[80], *p;
    unsigned char take[MAXWIN];
    int i, k, n, any;
    for (;;) {
        printf("Windows installations found:\n");
        for (i = 0; i < nwins; i++)
            printf("  %d  %-24s %s\n", i + 1, wins[i].dir, win_name(&wins[i]));
#ifdef UNINST
        printf("Remove " PKG " from which of them? Numbers (1%s), A = all, 0 = none: ", nwins > 1 ? " or 1,2" : "");
#else
        printf("Set up which of them? Numbers (1%s), A = all, 0 = none (DOS driver only): ",
               nwins > 1 ? " or 1,2" : "");
#endif
        fflush(stdout);
        if (!fgets(line, sizeof(line), stdin)) {
            printf("\n");
            return nwins;               /* no console input (redirected): all of them */
        }
        memset(take, 0, sizeof(take));
        any = 0;
        n = 1;
        for (p = line; *p && n; p++) {
            if (*p == ' ' || *p == ',' || *p == ';' || *p == '\t' || *p == '\r' || *p == '\n')
                continue;
            if (*p == 'a' || *p == 'A') {
                memset(take, 1, sizeof(take));
                any = 1;
            } else if (*p >= '0' && *p <= '9') {
                k = (int)strtol(p, &p, 10);
                p--;
                if (k == 0) {
                    any = 1;
                } else if (k <= nwins) {
                    take[k - 1] = 1;
                    any = 1;
                } else {
                    n = 0;
                }
            } else {
                n = 0;
            }
        }
        if (n && any)
            break;
        printf("Please answer with the numbers of the list.\n\n");
    }
    for (i = k = 0; i < nwins; i++)
        if (take[i])
            wins[k++] = wins[i];
    nwins = k;
    printf("\n");
    return nwins;
}

/* ---------------------------------------------------------------- INI files */

#ifdef UNINST
static void ini_del(TEXT *t, const char *sec, const char *key)
{
    int j = ini_find(t, sec, key, NULL);
    if (j >= 0)
        t_del(t, j);
}

static void ini_del_sec(TEXT *t, const char *sec)
{
    int h = ini_sec(t, sec), e;
    if (h < 0)
        return;
    e = ini_end(t, h);
    while (e > h)
        t_del(t, --e);
    if (h > 0 && h == t->n && !*skipws(t->l[h - 1]))
        t_del(t, h - 1);
}
#endif


/* checksum of the whole text, to leave files alone that an edit did not change */
static unsigned long t_sum(TEXT *t)
{
    unsigned long h = t->n;
    int i;
    const char *p;
    for (i = 0; i < t->n; i++) {
        for (p = t->l[i]; *p; p++) h = h * 31 + (unsigned char)*p;
        h = h * 31 + '\n';
    }
    return h;
}

static int ini_edit(const char *win, const char *file, void (*fn)(TEXT *, const char *), const char *arg)
{
    char path[PMAX];
    TEXT *t = t_new();
    unsigned long before;
    int r = 0;

    join(path, win, file);
    if (t_load(t, path)) {
        printf("  Cannot read %s\n", path);
        t_free(t);
        return -1;
    }
    before = t_sum(t);
    fn(t, arg);
    if (t_sum(t) != before)
        r = t_save(t, path);
    t_free(t);
    return r;
}

/* a WIN.INI program list (load=, run=): removes the entries whose file name (without
   extension) is 'name', then appends 'add'; 1 if changed */
static int list_edit(char *val, const char *name, const char *add)
{
    static char out[VMAX + PMAX];
    char tok[PMAX], bn[PMAX], *dot;
    const char *p = val, *s;
    int n, changed = 0;

    out[0] = 0;
    for (;;) {
        while (*p && (SP(*p) || *p == ','))
            p++;
        if (!*p)
            break;
        s = p;
        while (*p && !SP(*p) && *p != ',')
            p++;
        n = p - s;
        if (n >= PMAX)
            n = PMAX - 1;
        memcpy(tok, s, n);
        tok[n] = 0;
        strcpy(bn, base(tok));
        if ((dot = strchr(bn, '.')) != NULL)
            *dot = 0;
        if (!stricmp(bn, name)) {
            changed = 1;
            continue;
        }
        if (out[0])
            strcat(out, " ");
        strcat(out, tok);
    }
    if (add) {
        if (out[0])
            strcat(out, " ");
        strcat(out, add);
        changed = 1;
    }
    if (strlen(out) >= VMAX)
        return 0;
    if (changed)
        strcpy(val, out);
    return changed;
}

/* ---------------------------------------------------------------- Windows 1.x/2.x
   Windows 1.x/2.x Setup links the core modules (KERNEL ... MOUSE ... USER) into WIN100.BIN /
   WIN200.BIN and WIN100.OVL / WIN200.OVL; without a mouse chosen in Setup, the MOUSE module
   is a stub and Windows shows no pointer at all.
    - .BIN: KERNEL's DOS header, then per module the NE header with its tables (without the
      non-resident names), the PRELOAD segments (with their relocation records) and the
      PRELOAD resources, each on a paragraph boundary; NE+08h holds the paragraph of the
      next module (0 = end),
    - .OVL: per module the non-resident names (NE+2Ch = paragraph in the .OVL), the segments
      that are not preloaded and a copy of every resource and of every preloaded
      discardable segment (to reload them),
    - segment / resource offsets are paragraphs in the .BIN for preloaded objects and in the
      .OVL otherwise; for preloaded discardable segments the minimum allocation field and for
      preloaded resources the reserved handle field hold the paragraph of the .OVL copy.
   PLATINST replaces the MOUSE module with PLATMO12.DRV (PLATMOU built for Windows 1.x/2.x):
   its .OVL part is appended to the .OVL, the modules after it move in the .BIN. The files as
   they were are kept as WIN?00.WPB / WIN?00.WPO; PLATUNIN links their MOUSE module back. */
#define NE_PRELOAD 0x0040
#define NE_DISCARD 0x1000
#define NE_RELOCS  0x0100
#define MAXSEG     16
#define MAXRES     64

static unsigned char __far nehdr[0x800];   /* far: DGROUP is full */
static char __far cbuf[4096];

static unsigned rdw(const unsigned char *p)
{
    return p[0] | (p[1] << 8);
}

static void wrw(unsigned char *p, unsigned v)
{
    p[0] = (unsigned char)v;
    p[1] = (unsigned char)(v >> 8);
}

static unsigned fgetw(FILE *f, long pos)
{
    unsigned char b[2] = { 0, 0 };
    fseek(f, pos, SEEK_SET);
    fread(b, 1, 2, f);
    return rdw(b);
}

static int fcopy(FILE *o, FILE *i, long pos, long n)
{
    fseek(i, pos, SEEK_SET);
    while (n > 0) {
        size_t k = n > (long)sizeof(cbuf) ? sizeof(cbuf) : (size_t)n;
        if (fread(cbuf, 1, k, i) != k || fwrite(cbuf, 1, k, o) != k)
            return 0;
        n -= k;
    }
    return 1;
}

static long fpad(FILE *o)
{
    long p = ftell(o);
    while (p & 15) {
        fputc(0, o);
        p++;
    }
    return p;
}

static long pad16(long n)
{
    return (n + 15) & ~15L;
}

/* position of the module 'name' in the .BIN and of the next module */
static int find_module(FILE *b, const char *name, long *start, long *end)
{
    long ne = 0x400;
    unsigned len = strlen(name);
    int n;
    for (n = 0; n < 64; n++) {
        unsigned char h[0x40], nm[16];
        unsigned nxt, rn;
        fseek(b, ne, SEEK_SET);
        if (fread(h, 1, 0x40, b) != 0x40 || h[0] != 'N' || h[1] != 'E')
            return 0;
        nxt = rdw(h + 8);
        rn = rdw(h + 0x26);
        fseek(b, ne + rn, SEEK_SET);
        fread(nm, 1, sizeof(nm), b);
        if (nm[0] == len && !memcmp(nm + 1, name, len)) {
            *start = ne;
            *end = (long)nxt << 4;
            return nxt != 0;
        }
        if (!nxt)
            return 0;
        ne = (long)nxt << 4;
    }
    return 0;
}

/* the description of the module (first non-resident name, in the .OVL); "" if none */
static void module_desc(const char *binp, const char *ovlp, const char *name, char *out, unsigned max)
{
    FILE *b = fopen(binp, "rb"), *o = fopen(ovlp, "rb");
    long s, e;
    unsigned n;
    out[0] = 0;
    if (b && o && find_module(b, name, &s, &e)) {
        fseek(o, (long)fgetw(b, s + 0x2C) << 4, SEEK_SET);
        n = fgetc(o) & 0xFF;
        if (n >= max)
            n = max - 1;
        n = fread(out, 1, n, o);
        out[n] = 0;
    }
    if (b)
        fclose(b);
    if (o)
        fclose(o);
}

/* add delta paragraphs to the .BIN offsets of the modules from ne on */
static int shift_modules(FILE *f, long ne, int delta)
{
    int n;
    for (n = 0; n < 64 && ne; n++) {
        unsigned char h[0x40];
        unsigned nxt, segtab, restab, resnam, nseg, i;
        fseek(f, ne, SEEK_SET);
        if (fread(h, 1, 0x40, f) != 0x40)
            return 0;
        if (h[0] != 'N' || h[1] != 'E')
            return 1;                           /* end block (zeros) */
        nxt = rdw(h + 8);
        if (nxt)
            wrw(h + 8, nxt + delta);
        fseek(f, ne, SEEK_SET);
        fwrite(h, 1, 0x40, f);
        segtab = rdw(h + 0x22);
        restab = rdw(h + 0x24);
        resnam = rdw(h + 0x26);
        nseg = rdw(h + 0x1C);
        if (nseg * 8U > sizeof(cbuf))
            return 0;
        fseek(f, ne + segtab, SEEK_SET);
        fread(cbuf, 1, nseg * 8, f);
        for (i = 0; i < nseg; i++) {
            unsigned char *e = (unsigned char *)cbuf + i * 8;
            if (rdw(e) && (rdw(e + 4) & NE_PRELOAD))
                wrw(e, rdw(e) + delta);
        }
        fseek(f, ne + segtab, SEEK_SET);
        fwrite(cbuf, 1, nseg * 8, f);
        if (resnam > restab + 2) {
            unsigned len = resnam - restab, q = 2;
            if (len > sizeof(cbuf))
                return 0;
            fseek(f, ne + restab, SEEK_SET);
            fread(cbuf, 1, len, f);
            while (q + 8 <= len && rdw((unsigned char *)cbuf + q)) {
                unsigned cnt = rdw((unsigned char *)cbuf + q + 2), j;
                q += 8;
                for (j = 0; j < cnt && q + 12 <= len; j++, q += 12) {
                    unsigned char *e = (unsigned char *)cbuf + q;
                    if (rdw(e + 4) & NE_PRELOAD)
                        wrw(e, rdw(e) + delta);
                }
            }
            fseek(f, ne + restab, SEEK_SET);
            fwrite(cbuf, 1, len, f);
        }
        ne = nxt ? ((long)(nxt + delta) << 4) : 0;
    }
    return 1;
}

/* <binp>/<ovlp> made from srcb/srco with the NE file drv as module 'name' (srcb / srco may
   be binp / ovlp themselves); 0 = error, the files are not changed then */
static int link_module(const char *drv, const char *srcb, const char *srco, const char *binp,
                       const char *ovlp, const char *name)
{
    FILE *d = 0, *b = 0, *o = 0, *nb = 0, *no = 0;
    static char tb[PMAX], to[PMAX];
    static long segpos[MAXSEG], segsz[MAXSEG], respos[MAXRES], ressz[MAXRES];
    long ne, nonres, start, end, cur, opos, ovlend, binlen;
    unsigned hl, nseg, segtab, restab, resnam, i, nres = 0, q, nonreslen;
    int ok = 0;
    dir_of(tb, binp);
    join(to, tb, "PLAT.$O$");
    join(tb, tb, "PLAT.$B$");
    d = fopen(drv, "rb");
    b = fopen(srcb, "rb");
    o = fopen(srco, "rb");
    if (!d || !b || !o || fgetw(d, 0) != 0x5A4D)
        goto out;
    ne = fgetw(d, 0x3C) | ((long)fgetw(d, 0x3E) << 16);
    fseek(d, ne, SEEK_SET);
    if (fread(nehdr, 1, 0x40, d) != 0x40 || nehdr[0] != 'N' || nehdr[1] != 'E')
        goto out;
    nonres = rdw(nehdr + 0x2C) | ((long)rdw(nehdr + 0x2E) << 16);
    if (nonres <= ne || nonres - ne > (long)sizeof(nehdr))
        goto out;
    hl = (unsigned)(nonres - ne);
    fseek(d, ne, SEEK_SET);
    fread(nehdr, 1, hl, d);
    nonreslen = rdw(nehdr + 0x20);
    nseg = rdw(nehdr + 0x1C);
    segtab = rdw(nehdr + 0x22);
    restab = rdw(nehdr + 0x24);
    resnam = rdw(nehdr + 0x26);
    if (nseg > MAXSEG || rdw(nehdr + 0x32) != 4 || !find_module(b, name, &start, &end))
        goto out;
    fseek(b, 0, SEEK_END);
    binlen = ftell(b);
    fseek(o, 0, SEEK_END);
    ovlend = pad16(ftell(o));
    /* layout */
    cur = start + pad16(hl);
    opos = ovlend;
    wrw(nehdr + 0x2C, (unsigned)(opos >> 4));
    wrw(nehdr + 0x2E, 0);
    opos += pad16(nonreslen);
    for (i = 0; i < nseg; i++) {
        unsigned char *e = nehdr + segtab + i * 8;
        unsigned fl = rdw(e + 4);
        segpos[i] = (long)rdw(e) << 4;
        segsz[i] = 0;
        if (!segpos[i])
            continue;
        segsz[i] = rdw(e + 2) ? rdw(e + 2) : 0x10000L;
        if (fl & NE_RELOCS)
            segsz[i] += 2 + 8L * fgetw(d, segpos[i] + segsz[i]);
        if (fl & NE_PRELOAD) {
            wrw(e, (unsigned)(cur >> 4));
            cur += pad16(segsz[i]);
            if (fl & NE_DISCARD) {
                wrw(e + 6, (unsigned)(opos >> 4));
                opos += pad16(segsz[i]);
            }
        } else {
            wrw(e, (unsigned)(opos >> 4));
            opos += pad16(segsz[i]);
        }
    }
    if (resnam > restab + 2) {
        if (rdw(nehdr + restab) != 4)
            goto out;
        q = restab + 2;
        while (q + 8 <= resnam && rdw(nehdr + q)) {
            unsigned cnt = rdw(nehdr + q + 2), j;
            q += 8;
            for (j = 0; j < cnt; j++, q += 12) {
                unsigned char *e = nehdr + q;
                if (nres >= MAXRES)
                    goto out;
                respos[nres] = (long)rdw(e) << 4;
                ressz[nres] = (long)rdw(e + 2) << 4;
                if (rdw(e + 4) & NE_PRELOAD) {
                    wrw(e, (unsigned)(cur >> 4));
                    cur += ressz[nres];
                    wrw(e + 8, (unsigned)(opos >> 4));
                } else {
                    wrw(e, (unsigned)(opos >> 4));
                    wrw(e + 8, 0);
                }
                opos += ressz[nres];
                nres++;
            }
        }
    }
    wrw(nehdr + 8, (unsigned)(cur >> 4));       /* next module */
    nehdr[0x0A] = nehdr[0x0B] = 0;
    /* new .BIN */
    nb = fopen(tb, "w+b");
    no = fopen(to, "wb");
    if (!nb || !no || !fcopy(nb, b, 0, start))
        goto out;
    fwrite(nehdr, 1, hl, nb);
    fpad(nb);
    for (i = 0; i < nseg; i++)
        if (segpos[i] && (rdw(nehdr + segtab + i * 8 + 4) & NE_PRELOAD)) {
            if (!fcopy(nb, d, segpos[i], segsz[i]))
                goto out;
            fpad(nb);
        }
    q = restab + 2;
    nres = 0;
    if (resnam > restab + 2)
        while (q + 8 <= resnam && rdw(nehdr + q)) {
            unsigned cnt = rdw(nehdr + q + 2), j;
            q += 8;
            for (j = 0; j < cnt; j++, q += 12, nres++)
                if (rdw(nehdr + q + 4) & NE_PRELOAD) {
                    if (!fcopy(nb, d, respos[nres], ressz[nres]))
                        goto out;
                    fpad(nb);
                }
        }
    if (ftell(nb) != cur || !fcopy(nb, b, end, binlen - end))
        goto out;
    binlen = ftell(nb);
    if (!shift_modules(nb, cur, (int)((cur - end) >> 4)))
        goto out;
    {   /* KERNEL's DOS header describes the whole file */
        unsigned char m[4];
        wrw(m, (unsigned)(binlen % 512));
        wrw(m + 2, (unsigned)((binlen + 511) / 512));
        fseek(nb, 2, SEEK_SET);
        fwrite(m, 1, 4, nb);
    }
    /* new .OVL: the old one and the module's part */
    fseek(o, 0, SEEK_END);
    if (!fcopy(no, o, 0, ftell(o)))
        goto out;
    fpad(no);
    if (!fcopy(no, d, nonres, nonreslen))
        goto out;
    fpad(no);
    for (i = 0; i < nseg; i++) {
        unsigned fl = rdw(nehdr + segtab + i * 8 + 4);
        if (segpos[i] && (!(fl & NE_PRELOAD) || (fl & NE_DISCARD))) {
            if (!fcopy(no, d, segpos[i], segsz[i]))
                goto out;
            fpad(no);
        }
    }
    for (i = 0; i < nres; i++)
        if (!fcopy(no, d, respos[i], ressz[i]))
            goto out;
    if (ftell(no) != opos)
        goto out;
    ok = 1;
out:
    if (d)
        fclose(d);
    if (b)
        fclose(b);
    if (o)
        fclose(o);
    if (nb && fclose(nb))
        ok = 0;
    if (no && fclose(no))
        ok = 0;
    if (ok) {
        remove(binp);
        remove(ovlp);
        ok = !rename(tb, binp) && !rename(to, ovlp);
    } else {
        remove(tb);
        remove(to);
    }
    return ok;
}

static void old_names(const struct winst *w, char *binp, char *ovlp, char *wpb, char *wpo)
{
    const char *v = w->ver == WV_1X ? "WIN100" : "WIN200";
    sprintf(binp, "%s\\%s.BIN", w->dir, v);
    sprintf(ovlp, "%s\\%s.OVL", w->dir, v);
    sprintf(wpb, "%s\\%s.WPB", w->dir, v);
    sprintf(wpo, "%s\\%s.WPO", w->dir, v);
}

#ifndef UNINST
static int no_ps2;

static void sys_install(TEXT *t, const char *unused)
{
    char cur[VMAX];
    (void)unused;
    if (ini_find(t, "boot", "mouse.drv", cur) < 0)
        cur[0] = 0;
    if (stricmp(cur, "platmou.drv")) {
        /* remember the previous driver for PLATUNIN */
        ini_set(t, SAVESEC, "OldMouse", cur);
        if (ini_find(t, "boot.description", "mouse.drv", cur) < 0)
            cur[0] = 0;
        ini_set(t, SAVESEC, "OldMouseDesc", cur);
    }
    ini_set(t, "boot", "mouse.drv", "platmou.drv");
    ini_set(t, "boot.description", "mouse.drv", MOUSEDESC);
    printf("  [boot] mouse.drv=platmou.drv\n");
}

static void win_install(TEXT *t, const char *wheel)
{
    char val[VMAX];
    int r = ini_find(t, "windows", "load", val);
    if (r == -2) {
        warn("the load= line in WIN.INI is too long; add %s to it yourself", wheel);
    } else {
        if (r < 0)
            val[0] = 0;
        if (list_edit(val, "PLATWHL", wheel)) {
            ini_set(t, "windows", "load", val);
            printf("  [windows] load=%s\n", val);
        } else
            warn("the load= line in WIN.INI is too long; add %s to it yourself", wheel);
    }
    if (ini_find(t, "WinWheel", "Lines", NULL) < 0)
        ini_set(t, "WinWheel", "Lines", "3");
    if (ini_find(t, "WinWheel", "Invert", NULL) < 0)
        ini_set(t, "WinWheel", "Invert", "0");
}

/* bytes of code and data of the module 'name' in the .BIN; -1 when it is not there */
static long module_size(const char *binp, const char *name)
{
    FILE *b = fopen(binp, "rb");
    long s, e, sum = -1;
    unsigned nseg, segtab, i, ln;
    if (!b)
        return -1;
    if (find_module(b, name, &s, &e)) {
        nseg = fgetw(b, s + 0x1C);
        segtab = fgetw(b, s + 0x22);
        for (sum = 0, i = 0; i < nseg && i < 64; i++) {
            ln = fgetw(b, s + segtab + i * 8 + 2);
            sum += ln ? ln : 0x10000L;
        }
    }
    fclose(b);
    return sum;
}

/* Windows 1.x/2.x: without a mouse chosen in Setup the MOUSE module is a stub of a few bytes
   and there is no pointer: PLATMO12.DRV takes its place. A mouse driver Setup put there stays. */
static int old_mouse_install(const struct winst *w, const char *dir)
{
    char binp[PMAX], ovlp[PMAX], wpb[PMAX], wpo[PMAX], drv[PMAX], desc[80];
    long size;
    old_names(w, binp, ovlp, wpb, wpo);
    join(drv, dir, "PLATMO12.DRV");
    if (!exists(binp) || !exists(ovlp) || !exists(drv)) {
        printf("  %s, %s or %s missing: the mouse driver is left as it is\n", binp, ovlp, drv);
        return 0;
    }
    module_desc(binp, ovlp, "MOUSE", desc, sizeof(desc));
    size = module_size(binp, "MOUSE");
    if (size < 0) {
        warn("%s has no MOUSE module: the mouse driver is left as it is", binp);
        return 0;
    }
    if (!strstr(desc, "PLATMOU")) {
        if (size > 256) {
            printf("  Mouse: the driver chosen in Setup stays (%s)\n", desc[0] ? desc : "MOUSE");
            return 0;
        }
        if (copy_file(binp, wpb) || copy_file(ovlp, wpo)) {
            printf("  Cannot write %s / %s\n", wpb, wpo);
            return -1;
        }
        printf("  %s, %s saved as %s, %s\n", binp, ovlp, base(wpb), base(wpo));
    }
    if (!link_module(drv, binp, ovlp, binp, ovlp, "MOUSE")) {
        printf("  Cannot link PLATMO12.DRV into %s (disk full or unknown format);\n"
               "  the files of Windows were not changed\n", binp);
        return -1;
    }
    printf("  PLATMO12.DRV linked into %s as the mouse driver\n", binp);
    return 0;
}

static int w9x_install(const struct winst *w, const char *dir);

static int windows_install(const struct winst *w, const char *dir)
{
    char src[PMAX], dst[PMAX], wheel[PMAX];
    const char *win = w->dir;

    if (IS9X(w))
        return w9x_install(w, dir);
    if (w->ver < WV_30) {
        /* the drivers of Windows 1.x/2.x are bound into WIN100/WIN200.BIN by their Setup;
           the mouse driver is linked in here. The core runs in DOS and in the real-mode copy
           of Windows; Windows/386 (WIN386) puts the CPU in V86 mode without a VCPI server,
           so the core is suspended while it runs. */
        if (w->ver == WV_386)
            printf("  Windows/386 (WIN386) suspends the driver while it runs (V86 mode, no VCPI);\n"
                   "  run the real-mode copy (WIN86.COM) for the driver inside Windows.\n");
        return old_mouse_install(w, dir);
    }
    join(src, dir, "PLATMOU.DRV");
    sprintf(dst, "%s\\SYSTEM\\PLATMOU.DRV", win);
    if (copy_file(src, dst)) {
        printf("  Cannot copy PLATMOU.DRV to %s\n", dst);
        return -1;
    }
    printf("  PLATMOU.DRV -> %s\n", dst);
    if (ini_edit(win, "SYSTEM.INI", sys_install, NULL))
        return -1;
    join(wheel, dir, "PLATWHL.EXE");
    if (ini_edit(win, "WIN.INI", win_install, wheel))
        return -1;
    return 0;
}
#else
static int mouse_restored;
static int win4g_delete_file;

/* the module 'name' of srcb / srco (WIN?00.BIN / .OVL) as an NE file again */
static int extract_module(const char *srcb, const char *srco, const char *name, const char *outp)
{
    static unsigned char mz[0x40];
    FILE *b = fopen(srcb, "rb"), *o = fopen(srco, "rb"), *f = 0;
    long s, e, pos, sz;
    unsigned hl, nseg, segtab, restab, resnam, i, q, fl, off;
    int ok = 0;
    if (!b || !o || !find_module(b, name, &s, &e))
        goto out;
    fseek(b, s, SEEK_SET);
    if (fread(nehdr, 1, 0x40, b) != 0x40)
        goto out;
    hl = rdw(nehdr + 4) + rdw(nehdr + 6);       /* the entry table ends the resident tables */
    if (hl < 0x40 || hl > sizeof(nehdr) || hl > e - s)
        goto out;
    fseek(b, s, SEEK_SET);
    fread(nehdr, 1, hl, b);
    nseg = rdw(nehdr + 0x1C);
    segtab = rdw(nehdr + 0x22);
    restab = rdw(nehdr + 0x24);
    resnam = rdw(nehdr + 0x26);
    if (nseg > MAXSEG || !(f = fopen(outp, "w+b")))
        goto out;
    memset(mz, 0, sizeof(mz));
    mz[0] = 'M';
    mz[1] = 'Z';
    mz[8] = 4;                                  /* header paragraphs */
    mz[0x3C] = 0x40;
    fwrite(mz, 1, 0x40, f);
    fwrite(nehdr, 1, hl, f);
    /* non-resident names (paragraph in the .OVL) */
    pos = ftell(f);
    if (!fcopy(f, o, (long)rdw(nehdr + 0x2C) << 4, rdw(nehdr + 0x20)))
        goto out;
    wrw(nehdr + 0x2C, (unsigned)pos);
    wrw(nehdr + 0x2E, 0);
    for (i = 0; i < nseg; i++) {
        unsigned char *t = nehdr + segtab + i * 8;
        FILE *src;
        off = rdw(t);
        fl = rdw(t + 4);
        if (!off)
            continue;
        src = (fl & NE_PRELOAD) ? b : o;
        sz = rdw(t + 2) ? rdw(t + 2) : 0x10000L;
        if (fl & NE_RELOCS)
            sz += 2 + 8L * fgetw(src, ((long)off << 4) + sz);
        pos = fpad(f);
        if (!fcopy(f, src, (long)off << 4, sz))
            goto out;
        wrw(t, (unsigned)(pos >> 4));
        if ((fl & NE_PRELOAD) && (fl & NE_DISCARD))
            wrw(t + 6, rdw(t + 2));             /* the field held the .OVL copy */
    }
    if (resnam > restab + 2) {
        if (rdw(nehdr + restab) != 4)
            goto out;
        q = restab + 2;
        while (q + 8 <= resnam && rdw(nehdr + q)) {
            unsigned cnt = rdw(nehdr + q + 2), j;
            q += 8;
            for (j = 0; j < cnt; j++, q += 12) {
                unsigned char *t = nehdr + q;
                FILE *src = (rdw(t + 4) & NE_PRELOAD) ? b : o;
                pos = fpad(f);
                if (!fcopy(f, src, (long)rdw(t) << 4, (long)rdw(t + 2) << 4))
                    goto out;
                wrw(t, (unsigned)(pos >> 4));
                wrw(t + 8, 0);
            }
        }
    }
    wrw(nehdr + 0x32, 4);
    nehdr[8] = nehdr[9] = 0;
    fseek(f, 0x40, SEEK_SET);
    fwrite(nehdr, 1, hl, f);
    ok = !ferror(f);
out:
    if (b)
        fclose(b);
    if (o)
        fclose(o);
    if (f && fclose(f))
        ok = 0;
    if (!ok)
        remove(outp);
    return ok;
}

/* Windows 1.x/2.x: the MOUSE module of the files before PLATINST is linked back */
static void old_mouse_remove(const struct winst *w)
{
    char binp[PMAX], ovlp[PMAX], wpb[PMAX], wpo[PMAX], tmp[PMAX], desc[80];
    old_names(w, binp, ovlp, wpb, wpo);
    if (!exists(wpb) || !exists(wpo))
        return;
    module_desc(binp, ovlp, "MOUSE", desc, sizeof(desc));
    if (strstr(desc, "PLATMOU")) {
        join(tmp, w->dir, "PLAT.$M$");
        if (extract_module(wpb, wpo, "MOUSE", tmp) && link_module(tmp, binp, ovlp, binp, ovlp, "MOUSE"))
            printf("  %s: the mouse driver of Setup linked back\n", binp);
        else
            warn("cannot link the old mouse driver back into %s", binp);
        remove(tmp);
    }
    if (del_file(wpb) == 0 && del_file(wpo) == 0)
        printf("  %s, %s deleted\n", wpb, wpo);
}

static void sys_remove(TEXT *t, const char *win)
{
    char cur[VMAX], old[VMAX], desc[VMAX], f[PMAX];

    mouse_restored = 0;
    if (ini_find(t, "boot", "mouse.drv", cur) >= 0 && !stricmp(cur, "platmou.drv")) {
        if (ini_find(t, SAVESEC, "OldMouse", old) < 0)
            strcpy(old, DEFMOUSE);
        if (ini_find(t, SAVESEC, "OldMouseDesc", desc) < 0)
            strcpy(desc, DEFDESC);
        if (old[0]) {
            ini_set(t, "boot", "mouse.drv", old);
            printf("  [boot] mouse.drv=%s\n", old);
            sprintf(f, "%s\\SYSTEM\\%s", win, old);
            if (!exists(f))
                warn("%s is missing; choose a mouse in Windows Setup", f);
        } else
            ini_del(t, "boot", "mouse.drv");
        if (desc[0])
            ini_set(t, "boot.description", "mouse.drv", desc);
        else
            ini_del(t, "boot.description", "mouse.drv");
    }
    if (ini_find(t, "boot", "mouse.drv", cur) < 0 || stricmp(cur, "platmou.drv"))
        mouse_restored = 1;
    ini_del_sec(t, SAVESEC);
}

static void win_remove(TEXT *t, const char *unused)
{
    char val[VMAX];
    (void)unused;
    if (ini_find(t, "windows", "load", val) >= 0 && list_edit(val, "PLATWHL", NULL)) {
        ini_set(t, "windows", "load", val);
        printf("  [windows] load=%s\n", val);
    }
    ini_del_sec(t, "WinWheel");
}

static int w9x_remove(const struct winst *w);
static void report_delete_failure(const char *path, int defer);

static int windows_remove(const struct winst *w)
{
    char f[PMAX];
    char *win = (char *)w->dir;

    if (w->ver < WV_30)
        return 0;
    if (IS9X(w))
        return w9x_remove(w);
    if (ini_edit(win, "SYSTEM.INI", sys_remove, win))
        return -1;
    if (ini_edit(win, "WIN.INI", win_remove, NULL))
        return -1;
    sprintf(f, "%s\\SYSTEM\\PLATMOU.DRV", win);
    if (mouse_restored && del_file(f) == 0)
        printf("  %s deleted\n", f);
    return 0;
}
#endif

/* ---------------------------------------------------------------- Windows 95/98/96 */
/* 1 if the line is device=<name> (name compared without path) */
static int device_is(const char *ln, const char *name)
{
    char v[PMAX];
    const char *p = skipws(ln), *eq;
    if (strnicmp(p, "device", 6))
        return 0;
    p = skipws(p + 6);
    if (*p != '=')
        return 0;
    eq = skipws(p + 1);
    if (strlen(eq) >= PMAX)
        return 0;
    strcpy(v, eq);
    rtrim(v);
    return !stricmp(base(v), base(name)) || !stricmp(v, name);
}

/* [386Enh] device=<name>: WIN4G.VXD moves the PCI resources above 4G below 4G at every start,
   before the Plug and Play PCI enumerator runs (Windows ME has no CONFIG.SYS driver that
   could do it); PLAT.VXD loaded at the start is the DevLoader of the drivers */
#define W4G "win4g.vxd"
#define PLATV "plat.vxd"
#ifndef UNINST
/* 1 if [386Enh] has device=<name> already (name compared without path, case-insensitive) */
static int dev_present(TEXT *t, const char *name)
{
    int h = ini_sec(t, "386Enh"), e, j;
    if (h < 0)
        return 0;
    e = ini_end(t, h);
    for (j = h + 1; j < e; j++)
        if (device_is(t->l[j], name))
            return 1;
    return 0;
}

static void dev_add(TEXT *t, const char *name)
{
    int h = ini_sec(t, "386Enh"), e;
    char line[PMAX + 8];
    if (h < 0) {
        ini_set(t, "386Enh", "device", name);
    } else {
        e = ini_end(t, h);
        while (e - 1 > h && !*skipws(t->l[e - 1]))
            e--;
        sprintf(line, "device=%s", name);
        t_ins(t, e, line);
    }
    printf("  [386Enh] device=%s\n", name);
}
#endif
#ifdef UNINST
static void dev_remove(TEXT *t, const char *name)
{
    int h = ini_sec(t, "386Enh"), e, j;
    if (h < 0)
        return;
    e = ini_end(t, h);
    for (j = h + 1; j < e; j++)
        if (device_is(t->l[j], name)) {
            t_del(t, j);
            printf("  [386Enh] device=%s removed\n", name);
            return;
        }
}
#endif

static const char *ps2_running_windows(char *running)
{
    const char *windir = getenv("WINDIR");
    return windir && strlen(windir) < PMAX && !truename(windir, running) ? running : NULL;
}

/* Use the SYSTEM directory for short paths in COMMAND.COM's command tail.
   START /W waits for the Windows program rather than its DOS launcher. */
static int ps2_export(const char *file, const char *key)
{
    const char *shell = getenv("COMSPEC");
    return shell && *shell &&
           spawnl(P_WAIT, shell, shell, "/C", "START", "/W", "..\\REGEDIT.EXE",
                  "/E", file, key, NULL) == 0;
}

static int ps2_reserve(const char *file)
{
    int handle;
    if (_dos_creatnew(file, _A_NORMAL, &handle)) return 0;
    _dos_close(handle);
    return 1;
}

/* Both replacement and deletion use the [rename] section of WININIT.INI. */
static int wininit_queue(const char *win, const char *dst, const char *src)
{
    char ini[PMAX], entry[2 * PMAX], *text;
    size_t spare, size, edited;
    long len;
    int result = -1;
    FILE *fp;

    if (strlen(win) + sizeof("\\WININIT.INI") > sizeof(ini) ||
        strlen(dst) >= PMAX || strlen(src) >= PMAX) return -1;
    sprintf(ini, "%s\\WININIT.INI", win);
    sprintf(entry, "%s=%s", dst, src);
    spare = strlen(entry) + sizeof("\r\n[rename]\r\n\r\n") - 1;

    fp = fopen(ini, "rb+");
    if (!fp && errno == ENOENT)
        fp = fopen(ini, "wb+");
    if (!fp) return -1;

    if (!fseek(fp, 0, SEEK_END) && (len = ftell(fp)) >= 0 &&
        (unsigned long)len <= (size_t)-1 - spare && !fseek(fp, 0, SEEK_SET)) {
        size = (size_t)len;
        text = malloc(size + spare);
        if (text) {
            if (fread(text, 1, size, fp) == size) {
                edited = wininit_add_rename(text, size, size + spare, entry);
                if (edited == size || (edited && !fseek(fp, 0, SEEK_SET) &&
                                       fwrite(text, 1, edited, fp) == edited))
                    result = 0;
            }
            free(text);
        }
    }
    return fclose(fp) ? -1 : result;
}

/* Clean up development installs that predate the removal of PLAT.PDR. */
static void ios_cleanup(const char *win)
{
    static const char pdr[] = "SYSTEM\\IOSUBSYS\\PLAT.PDR";
    char path[PMAX];
    struct _DOSERROR error;
    TEXT *t;
    int result;

    if (strlen(win) + sizeof(pdr) + 1 > sizeof(path))
        return;
    /* Discard any staged replacement before removing the installed PDR. */
    join(path, win, "SYSTEM\\IOSUBSYS\\PLAT.~PD");
    del_file(path);
    join(path, win, pdr);
    result = del_file(path);
    if (result == -1) {
        dosexterr(&error);
        if (win9x_defer_delete(win9x_box, result, error.exterror))
            wininit_queue(win, "NUL", path);
    }
    join(path, win, "IOS.INI");
    if (exists(path)) {
        t = t_new();
        if (!t_load(t, path) && ios_safelist_remove(t)) {
            result = t_save_text(t, path, 1);
            if (result == -2)
                warn("Cannot update IOS.INI. The original was kept in %s.", "IOS.~IN");
            else if (result)
                warn("Cannot update IOS.INI. The original was kept.", NULL);
        }
        t_free(t);
    }
}

#ifndef UNINST
/* a file Windows has open (the loaded VxD, the mouse driver): the copy goes next to it and
   WININIT.INI renames it at the next start of Windows */
static int w9x_copy_later(const char *src, const char *dst, const char *win)
{
    char tmp[PMAX];
    const char *e = strrchr(base(dst), '.');
    strcpy(tmp, dst);
    sprintf(tmp + (e ? e - dst : (int)strlen(dst)), ".~%.2s", e ? e + 1 : "");
    if (copy_file(src, tmp))
        return -1;
    return wininit_queue(win, dst, tmp);
}

/* the INF files in the INF directory of Windows: the files are in place already, so the
   CopyFiles lines go away. Windows takes the source of an INF found there from its own
   setup directory and would ask for the PLAT disk for every file. The INF files of the
   package directory keep them for Have Disk. */
static int inf_copy(const char *src, const char *dst)
{
    TEXT *t = t_new();
    FILE *f;
    const char *p;
    int i, bad = 0;
    if (t_load(t, src)) {
        t_free(t);
        return -1;
    }
    f = fopen(dst, "wb");
    if (!f) {
        t_free(t);
        return -1;
    }
    fputs("; installed by " INSTEXE ": the files are in place, the CopyFiles lines are left out\r\n", f);
    for (i = 0; i < t->n; i++) {
        p = skipws(t->l[i]);
        if (!strnicmp(p, "CopyFiles", 9) && (SP(p[9]) || p[9] == '='))
            continue;
        if (fputs(t->l[i], f) == EOF || fputs("\r\n", f) == EOF)
            bad = 1;
    }
    if (fclose(f))
        bad = 1;
    t_free(t);
    return bad ? -1 : 0;
}

/* Save the original file state before the copy, including across reinstalls. */
static void win4g_save(TEXT *t, const char *win)
{
    char f[PMAX];
    if (ini_find(t, SAVESEC, "OldWin4GFile", NULL) < 0) {
        w9x_path(f, win, 11, W4G);
        ini_set(t, SAVESEC, "OldWin4GFile", exists(f) ? "1" : "0");
    }
}

static void w9x_dev_install(TEXT *t, const char *win)
{
    char f[PMAX];
    w9x_path(f, win, 11, W4G);
    if (win4g_add_line(exists(f), dev_present(t, W4G))) {
        dev_add(t, W4G);
        ini_set(t, SAVESEC, "OldWin4G", "0");
    }
    if (!dev_present(t, PLATV))
        dev_add(t, PLATV);
}

#include "ps2pre.h"

static int ps2_preinstall(const char *win, enum ps2_preinstall_action action)
{
    char cwd[PMAX], system[PMAX];
    int result = -1;
    if (action == PS2_SETUP_DISABLED) return 0;
    if (action == PS2_SETUP_SKIP) {
        printf("  %s: skipping PS/2 export for Windows that is not running.\n", win);
        return 0;
    }
    if (strlen(win) + sizeof("\\SYSTEM") <= sizeof(system) && getcwd(cwd, sizeof(cwd))) {
        join(system, win, "SYSTEM");
        if (!_chdrive(toupper(system[0]) - 'A' + 1) && !chdir(system))
            result = ps2_make_pre();
        if (_chdrive(toupper(cwd[0]) - 'A' + 1) || chdir(cwd)) result = -1;
    }
    if (result)
        puts("  Cannot export the previous PS/2 mouse values. Setup stopped.\n"
             "  Run PLATINST from MS-DOS mode to let PLAT adopt the mouse\n"
             "  with its live settings at the next start, or run PLATINST /NOPS2.");
    return result;
}

static void ps2_disable(TEXT *t, const char *unused)
{
    char options[VMAX];
    (void)unused;
    if (ini_find(t, SAVESEC, "Options", options) < 0) options[0] = 0;
    if (list_edit(options, "NOPS2", "/NOPS2")) ini_set(t, SAVESEC, "Options", options);
}

#include "mouseini.h"

static int w9x_install(const struct winst *w, const char *dir)
{
    char src[PMAX], dst[PMAX];
    int i, n = 0, later = 0;
    if (ini_edit(w->dir, "SYSTEM.INI", win4g_save, (char *)w->dir))
        return -1;
    for (i = 0; w9xfiles[i].name; i++) {
        join(src, dir, w9xfiles[i].name);
        if (!exists(src))
            continue;
        w9x_path(dst, w->dir, w9xfiles[i].where, w9xfiles[i].name);
        if (w9xfiles[i].where == 17) {
            if (inf_copy(src, dst)) {
                printf("  Cannot write %s\n", dst);
                return -1;
            }
        } else if (copy_file(src, dst)) {
            if (w9x_copy_later(src, dst, w->dir)) {
                printf("  Cannot copy %s to %s\n", src, dst);
                return -1;
            }
            later++;
        }
        n++;
    }
    printf("  %d files -> %s\\SYSTEM and INF\n", n, w->dir);
    if (later)
        printf("  %d of them are in use and get replaced at the next start of Windows (WININIT.INI)\n", later);
    if (ini_edit(w->dir, "SYSTEM.INI", w9x_mouse_install, NULL))
        return -1;
    if (!no_ps2) {
        join(src, dir, "PLATWHL.EXE");
        if (ini_edit(w->dir, "WIN.INI", win_install, src))
            return -1;
    }
    if (ini_edit(w->dir, "SYSTEM.INI", w9x_dev_install, w->dir))
        return -1;
    ios_cleanup(w->dir);
    printf("  Plug and Play: Windows loads the drivers from the INF files.\n"
           "  Open Device Manager (Control Panel, System), select the device\n"
           "  (\"PCI Card\" or the I2C controller), Properties, Driver,\n"
           "  Change/Update Driver, Have Disk, and give\n"
           "  %s\\INF. A device Windows has not seen yet gets the\n"
           "  PLAT driver offered at the next start.\n", w->dir);
    return 0;
}
#else
#include "mouseini.h"

static int force_restore;

static void ps2_stand_in_warning(void)
{
    warn("PLAT never saw Windows' own mouse values; the standard PS/2 mouse driver "
         "was put back; check Device Manager%s", "");
}

/* Use short paths relative to SYSTEM for the real-mode command tail. */
static int ps2_dos_regedit(const char *file, const char *key)
{
    const char *ed = "..\\REGEDIT.EXE";
    const char *sd = "/L:..\\SYSTEM.DAT";
    const char *ud = "/R:..\\USER.DAT";
    if (!exists(ed)) return 0;
    if (key) return spawnl(P_WAIT, ed, ed, sd, ud, "/E", file, key, NULL) == 0;
    return spawnl(P_WAIT, ed, ed, sd, ud, file, NULL) == 0;
}

static void ps2_discard_stale_pre(int live)
{
    const char *mouse_key = PS2_CLASS_KEY "Mouse", *enum_key = "HKEY_LOCAL_MACHINE\\Enum";
    const char *mouse_tmp = "PLATPV.$$$", *enum_tmp = "PLATPE.$$$";
    FILE *classes, *enumeration;
    int (*export_key)(const char *, const char *) = live ? ps2_export : ps2_dos_regedit;
    if (!exists("PLATPS.PRE") || !ps2_reserve(mouse_tmp)) return;
    if (ps2_reserve(enum_tmp)) {
        if (export_key(mouse_tmp, mouse_key) && export_key(enum_tmp, enum_key)) {
            int stale;
            classes = fopen(mouse_tmp, "rb");
            enumeration = fopen(enum_tmp, "rb");
            stale = classes && enumeration && ps2_pre_is_stale(classes, enumeration);
            if (classes) fclose(classes);
            if (enumeration) fclose(enumeration);
            if (stale) del_file("PLATPS.PRE");
        }
        remove(enum_tmp);
    }
    remove(mouse_tmp);
}

static int ps2_import_backup(const char *backup, int *stand_in)
{
    const char *data = "PLATPI.REG", *cleanup = "PLATCL.REG";
    FILE *in, *out, *clear;
    int valid = 0;
    if (!ps2_reserve(data)) return 0;
    if (!ps2_reserve(cleanup)) {
        remove(data);
        return 0;
    }
    in = fopen(backup, "rt");
    out = fopen(data, "wb");
    clear = fopen(cleanup, "wb");
    if (in && out && clear) valid = ps2_prepare_import(in, out, clear, stand_in);
    if (in) fclose(in);
    if (out && fclose(out)) valid = 0;
    if (clear && fclose(clear)) valid = 0;
    if (valid) valid = ps2_dos_regedit(data, NULL) && ps2_dos_regedit(cleanup, NULL);
    remove(cleanup);
    remove(data);
    return valid;
}

/* Windows' own driver back on the PS/2 mouse devnode that PLAT.VXD took over (pnpin.c):
   in a DOS box the running VxD writes Windows' values back into the registry (V86 API
   function 4 at Appy time). In MS-DOS mode, prepare an import from the backup
   in SYSTEM. */
static int ps2_restore_here(int live)
{
    const char *reg = "PLATPS.REG", *bak = "PLATPS.BAK";
    const char *backup;
    union REGS r;
    struct SREGS s;
    unsigned long ent = 0;
    unsigned res = 0;
    int have_backup;
    have_backup = exists(reg) || exists(bak);
    if (live) {
        segread(&s);
        s.es = 0;
        r.x.ax = 0x1684;
        r.x.bx = PLAT_VXD_ID;
        r.x.di = 0;
        int86x(0x2F, &r, &r, &s);
        ent = ((unsigned long)s.es << 16) | r.x.di;
        if (ent) {
            unsigned tries = 100, failures = 4;
            do {
                _asm {
                    mov ax, 4
                    call dword ptr ent
                    mov res, ax
                }
                if (res != 0xFFFE && (res != 0xFFFD || !--failures)) break;
                delay(50);             /* let the system VM run the Appy callback */
            } while (--tries);
            if (res == 0xFFFF) {
                _asm {                 /* older PLAT.VXD */
                    mov ax, 3
                    call dword ptr ent
                }
                /* The old result cannot confirm a complete restore. */
            }
        }
        switch (ps2_box_result(ent, res, have_backup, force_restore)) {
        case PS2_BOX_STAND_IN:
        case PS2_BOX_RESTORED:
            if (res == PLAT_PS2_STAND_IN) ps2_stand_in_warning();
            else printf("  PS/2 mouse: Windows' own driver restored in the registry\n");
            del_file("PLATPS.PRE");
            del_file(reg);
            del_file(bak);
            return 0;
        case PS2_BOX_NO_RESTORE:
            ps2_discard_stale_pre(1);
            return 0;
        case PS2_BOX_FORCE:
            warn("PS/2 registry restore was not confirmed. /FORCE keeps any backups and continues.\n"
                 "  In Device Manager, switch the PS/2 mouse back to the Windows mouse driver%s", "");
            return 0;
        case PS2_BOX_REFUSE:
            break;
        }
    } else if (have_backup) {
        int stand_in;
        backup = exists(reg) ? reg : bak;
        if (ps2_import_backup(backup, &stand_in)) {
            if (stand_in) ps2_stand_in_warning();
            else printf("  PS/2 mouse: Windows' own driver restored in the registry (REGEDIT %s)\n", backup);
            del_file("PLATPS.PRE");
            del_file(reg);
            del_file(bak);
            return 0;
        }
    } else {
        ps2_discard_stale_pre(0);
        return 0;
    }
    warn("PS/2 registry restore was not confirmed. PLAT files and any registry backups were kept.\n"
         "  Retry in Windows, or use MS-DOS mode to import the backup where available.\n"
         "  In Device Manager, switch the PS/2 mouse back to the Windows mouse driver,\n"
         "  then run PLATUNIN /FORCE in Windows to continue and keep the backups%s", "");
    return -1;
}

static int ps2_restore(const char *win)
{
    char cwd[PMAX], system[PMAX];
    int result = -1;
    if (strlen(win) + sizeof("\\SYSTEM") > sizeof(system) || !getcwd(cwd, sizeof(cwd))) return -1;
    join(system, win, "SYSTEM");
    if (!_chdrive(toupper(system[0]) - 'A' + 1) && !chdir(system))
        result = ps2_restore_here(win9x_box);
    if (_chdrive(toupper(cwd[0]) - 'A' + 1) || chdir(cwd)) return -1;
    return result;
}

/* 1 if WINUSB, WINDISK or WINAUDIO has its Windows 95/98/ME VxD installed: WIN4G.VXD is
   shared with them and stays for them */
static int win4g_other(const char *win)
{
    static const char *const vxd[] = { "WINUSB.VXD", "WINDISK.VXD", "WINAUDIO.VXD" };
    char f[PMAX];
    int i;
    for (i = 0; i < 3; i++) {
        w9x_path(f, win, 11, vxd[i]);
        if (exists(f))
            return 1;
    }
    return 0;
}

static void w9x_sys_remove(TEXT *t, const char *win)
{
    char old[VMAX];
    int other, has_line_record;

    vmouse_remove(t, NULL);
    other = win4g_other(win);
    has_line_record = ini_find(t, SAVESEC, "OldWin4G", old) >= 0;
    if (win4g_remove_line(has_line_record ? old : NULL, other))
        dev_remove(t, W4G);
    win4g_delete_file = win4g_remove(
        ini_find(t, SAVESEC, "OldWin4GFile", old) < 0 || old[0] != '0', other);
    dev_remove(t, PLATV);
    sys_remove(t, win);
}

static int w9x_remove(const struct winst *w)
{
    char f[PMAX];
    int i, n = 0;
    printf("  Remove the PLAT devices in Device Manager first; the files go now.\n");
    if (ini_edit(w->dir, "SYSTEM.INI", w9x_sys_remove, w->dir))
        return -1;
    if (ini_edit(w->dir, "WIN.INI", win_remove, NULL))
        return -1;
    ios_cleanup(w->dir);
    for (i = 0; w9xfiles[i].name; i++) {
        struct _DOSERROR error;
        int result;
        if (!stricmp(w9xfiles[i].name, "WIN4G.VXD") && !win4g_delete_file)
            continue;
        w9x_path(f, w->dir, w9xfiles[i].where, w9xfiles[i].name);
        result = del_file(f);
        if (result == 0) {
            n++;
        } else if (result == -1) {
            dosexterr(&error);
            report_delete_failure(f, win9x_defer_delete(win9x_box, result, error.exterror));
        }
    }
    printf("  %d files deleted\n", n);
    return 0;
}
#endif

/* ---------------------------------------------------------------- main */

static void own_dir(char *out, const char *argv0)
{
    char full[PMAX];
    if (truename(argv0, full))
        strcpy(full, argv0);
    dir_of(out, full);
}

#ifndef UNINST
static void usage(void)
{
    printf("Usage: " INSTEXE " [directory] [/W:windir] [/NOWIN] [/DOS] [/FORCE] [/O options...]\n\n"
           "  directory  where to install (default: the directory of the newest Windows chosen)\n"
           "  /W:windir  only this Windows (default: setup lists the Windows installations\n"
           "             it finds and asks which ones to set up)\n"
           "  /ALL       every supported Windows found, without asking\n"
           "  /NOWIN     do not set up PLATMOU.DRV and PLATWHL.EXE\n"
           "  /NOPS2     skip PS/2 mouse setup on Windows 95/98/ME\n"
           "  /DOS       Windows 95/98: also load " SYSFILE " from CONFIG.SYS (DOS sessions)\n"
           "  /FORCE     install even when WINUSB is found\n"
           "  /O ...     everything after /O becomes the " SYSFILE " options,\n"
           "             e.g. " INSTEXE " /O /R:3\n"
           "             (without /O the options of an existing installation are kept)\n");
}

/* record 0001, section 6: the host stands down when WINUSB is there, so the installer
   refuses to install over it without /FORCE. WINUSB is found by its INT 2Fh D4h answer
   BX 3357h, by WINUSB.386 / WINUSB.VXD (device 3D34h or a device= line in [386Enh]),
   or by WINMOUSE.DRV configured as mouse.drv. */
static int winusb_present(void)
{
    union REGS r;
    struct SREGS s;
    int i;

    r.x.ax = WINUSB_MPLEX << 8;             /* AH = D4h, AL = 00h */
    int86(0x2F, &r, &r);
    if (r.h.al == 0xFF && r.x.bx == WINUSB_MX_BX)
        return 1;

    segread(&s);
    s.es = 0;
    r.x.ax = 0x1684;
    r.x.bx = WINUSB_VXD_ID;
    r.x.di = 0;
    int86x(0x2F, &r, &r, &s);
    if (s.es || r.x.di)
        return 1;

    for (i = 0; i < nwins; i++) {
        TEXT *t = t_new();
        char f[PMAX], cur[VMAX];
        join(f, wins[i].dir, "SYSTEM.INI");
        if (t_load(t, f) == 0) {
            if (ini_find(t, "boot", "mouse.drv", cur) >= 0 &&
                !stricmp(base(cur), "winmouse.drv")) {
                t_free(t);
                return 1;
            }
            if (dev_present(t, "winusb.386") || dev_present(t, "winusb.vxd")) {
                t_free(t);
                return 1;
            }
        }
        t_free(t);
    }
    return 0;
}

int main(int argc, char **argv)
{
    char src[PMAX], dir[PMAX] = "", win[PMAX] = "", opts[256] = "";
    char from[PMAX], to[PMAX], cfg[PMAX];
    int i, useropts = 0, nowin = 0, allwin = 0, force = 0, same, copied = 0, inwin, pick;

    bootdrv = boot_drive();
    _harderr(critical_error);
    printf(PKG " setup\n\n");
    for (i = 1; i < argc; i++) {
        char *a = argv[i];
        if (a[0] == '/' || a[0] == '-') {
            if (!stricmp(a + 1, "O")) {
                for (i++; i < argc; i++) {
                    if (strlen(opts) + strlen(argv[i]) + 2 > sizeof(opts))
                        break;
                    if (opts[0])
                        strcat(opts, " ");
                    strcat(opts, argv[i]);
                }
                useropts = 1;
                break;
            } else if (!strnicmp(a + 1, "W:", 2) && a[3] && strlen(a + 3) < PMAX) {
                strcpy(win, a + 3);
                strip_slash(win);
            } else if (!stricmp(a + 1, "NOWIN")) {
                nowin = 1;
            } else if (!stricmp(a + 1, "ALL")) {
                allwin = 1;
            } else if (!stricmp(a + 1, "NOPS2")) {
                no_ps2 = 1;
            } else if (!stricmp(a + 1, "DOS")) {
                dosdrv = 1;
            } else if (!stricmp(a + 1, "FORCE")) {
                force = 1;
            } else {
                usage();
                return a[1] == '?' ? 0 : 1;
            }
        } else if (!dir[0] && strlen(a) < PMAX) {
            strcpy(dir, a);
        } else {
            usage();
            return 1;
        }
    }
    if (windows_running()) {
        printf("Please exit Windows (or the task switcher) and run " INSTEXE " from DOS.\n");
        return 2;
    }
    if (argc == 1) {
        /* no arguments: say what comes before the drives are searched */
        printf("Setup searches the drives for Windows installations, lists them and asks which\n"
               "ones to set up; then it changes CONFIG.SYS and the files of those Windows.\n"
               INSTEXE " /? lists the options (/W:windir for one Windows only).\n\n");
        if (!ask_yes("Continue", 1)) {
            printf("Nothing changed.\n");
            return 1;
        }
        printf("\n");
    }
    own_dir(src, argv[0]);
    for (i = 0; pkgfiles[i].name; i++) {
        pkg_file(from, src, pkgfiles[i].name);
        if (pkgfiles[i].need && !exists(from)) {
            printf("%s not found. Run " INSTEXE " from the package directory.\n", from);
            return 1;
        }
    }
    if (!nowin) {
        if (win_select(win, win[0] || allwin))
            return 1;
        if (!nwins && win[0]) {
            printf("No Windows installation supported by " PKG " was found in %s.\n", win);
            return 1;
        }
        if (!nwins) {
            /* plain DOS: the DOS driver alone */
            printf("No Windows installation found: the DOS driver only (/W:<windows directory> adds Windows).\n");
            nowin = 1;
        } else if (!win[0] && !allwin && !win_choose()) {
            printf("No Windows chosen: the DOS driver only.\n");
            nowin = 1;
        }
    }
    if (!force && winusb_present()) {
        printf("WINUSB is installed: its DOS driver, WINUSB.386 / WINUSB.VXD or WINMOUSE.DRV\n"
               "is present, and the PLAT host and WINUSB would both take the mouse driver and\n"
               "the PS/2 port. Remove WINUSB first, or run " INSTEXE " /FORCE to install anyway.\n");
        return 1;
    }
    if (!dir[0]) {
        /* default: the newest Windows found */
        pick = -1;
        for (i = 0; i < nwins; i++)
            if (pick < 0 || wins[i].ver > wins[pick].ver)
                pick = i;
        if (pick >= 0 && wins[pick].ver >= WV_30 && !IS9X(&wins[pick]))
            strcpy(dir, wins[pick].dir);
        else
            sprintf(dir, "%c:\\PLATDRV", bootdrv);
    }
    if (truename(dir, to)) {
        printf("Invalid directory: %s\n", dir);
        return 1;
    }
    strcpy(dir, to);
    if (strlen(dir) > 60) {
        printf("Directory name too long: %s\n", dir);
        return 1;
    }
    {
        char running[PMAX];
        int enabled = win9x_box && !nowin && !no_ps2;
        const char *active = enabled ? ps2_running_windows(running) : NULL;
        for (i = 0; i < nwins; i++) {
            enum ps2_preinstall_action action =
                ps2_preinstall_action(enabled, IS9X(&wins[i]), wins[i].dir, active);
            if (ps2_preinstall(wins[i].dir, action)) return 1;
        }
    }
    if (make_dir(dir)) {
        printf("Cannot create %s\n", dir);
        return 1;
    }
    same = !stricmp(src, dir);
    inwin = 0;
    for (i = 0; i < nwins; i++)
        if (!stricmp(dir, wins[i].dir))
            inwin = 1;
    printf("Installing to %s\n", dir);
    for (i = 0; !same && pkgfiles[i].name; i++) {
        pkg_file(from, src, pkgfiles[i].name);
        join(to, dir, pkgfiles[i].name);
        if (!exists(from) || (inwin && !stricmp(pkgfiles[i].name, "OEMSETUP.INF")))
            continue;       /* a generic name; do not mix it into the Windows directory */
        if (copy_file(from, to)) {
            printf("  Cannot copy %s to %s\n", from, to);
            return 1;
        }
        copied++;
    }
    if (!same)
        printf("  %d files copied\n", copied);

    sprintf(cfg, "%c:\\CONFIG.SYS", bootdrv);
    /* the DOS of Windows 95/98: Windows has the Plug and Play driver, the DOS driver is for
       DOS sessions only (/DOS); Windows ME has no CONFIG.SYS */
    if (win9x_installed() && !dosdrv) {
        printf("Windows 95/98/ME: " SYSFILE " not added to CONFIG.SYS (Windows has the Plug and Play driver; /DOS adds it for DOS mode)\n");
    } else {
        if (cfg_install(cfg, dir, useropts ? opts : NULL))
            return 1;
    }
    for (i = 0; !nowin && i < nwins; i++) {
        printf("%s (%s)\n", wins[i].dir, win_name(&wins[i]));
        if (windows_install(&wins[i], dir))
            return 1;
    }
    flush_disks();
    printf("\n" PKG " is installed%s. %s\n"
           "To remove it, run %s\\" UNINEXE ".\n",
           warnings ? " (see the warnings above)" : "",
           win9x_box ? "Install the drivers from Device Manager (see above)." : "Restart the computer to load it.",
           dir);
    return 0;
}

#else /* UNINST */

static void usage(void)
{
    printf("Usage: " UNINEXE " [/K] [/W:windir] [/Y] [/REBOOT] [/FORCE]\n\n"
           "  /K         keep the files, change only CONFIG.SYS, SYSTEM.INI and WIN.INI\n"
           "  /W:windir  only this Windows (default: the ones you pick of those found)\n"
           "  /Y         no questions (all Windows found, no confirmation)\n"
           "  /REBOOT    restart the computer when done\n"
           "  /FORCE     in a Windows DOS box, continue if PS/2 restore cannot be confirmed\n"
           "             and keep any registry backups\n\n"
           "Before it changes anything it lists what it will change and asks. The files of the\n"
           "package directory it is started from are kept (the driver's files are deleted only\n"
           "in the directory CONFIG.SYS loads the driver from).\n");
}

static int reboot_after;

/* a file Windows 95/98/ME has open (PLATWHL.EXE runs): NUL=<file> in WININIT.INI of the
   Windows the uninstaller runs in deletes it at the next start */
static int del_later(const char *path)
{
    const char *w = getenv("WINDIR");
    return win9x_box && w ? wininit_queue(w, "NUL", path) : -1;
}

static void report_delete_failure(const char *path, int defer)
{
    if (defer && del_later(path) == 0)
        printf("  %s is in use: deleted at the next start of Windows (WININIT.INI)\n", path);
    else
        warn("cannot delete %s", path);
}

static int uninstall(int argc, char **argv)
{
    char dir[PMAX] = "", own[PMAX], win[PMAX] = "", f[PMAX], cfg[PMAX], cfg2[PMAX];
    int i, keep = 0, n = 0, inwin, yes = 0;

    bootdrv = boot_drive();
    _harderr(critical_error);
    printf(PKG " uninstall\n\n");
    for (i = 1; i < argc; i++) {
        char *a = argv[i];
        if ((a[0] == '/' || a[0] == '-') && !stricmp(a + 1, "K"))
            keep = 1;
        else if ((a[0] == '/' || a[0] == '-') && !stricmp(a + 1, "REBOOT"))
            reboot_after = 1;
        else if ((a[0] == '/' || a[0] == '-') && !stricmp(a + 1, "Y"))
            yes = 1;
        else if ((a[0] == '/' || a[0] == '-') && !stricmp(a + 1, "FORCE"))
            force_restore = 1;
        else if ((a[0] == '/' || a[0] == '-') && !strnicmp(a + 1, "W:", 2) && a[3] && strlen(a + 3) < PMAX) {
            strcpy(win, a + 3);
            strip_slash(win);
        }
        else {
            usage();
            return (a[1] == '?') ? 0 : 1;
        }
    }
    if (windows_running()) {
        printf("Please exit Windows (or the task switcher) and run " UNINEXE " from DOS.\n");
        return 2;
    }
    if (win[0]) {
        if (!win_probe(win, &wins[0])) {
            printf("No Windows installation in %s\n", win);
            return 1;
        }
        nwins = 1;
    } else {
        win_scan();
        /* more than one: the user picks the ones to clean up */
        if (nwins > 1 && !yes && !win_choose() && !ask_yes("No Windows chosen. Remove the DOS driver only", 0))
            return 1;
    }
    if (win9x_box) {
        char running[PMAX];
        const char *active = ps2_running_windows(running);
        for (i = 0; i < nwins; i++) {
            if (win9x_uninstall_allowed(win9x_box, IS9X(&wins[i]), wins[i].dir, active)) continue;
            printf("  %s is not the running Windows installation. Nothing changed.\n"
                   "  Select the running installation or run PLATUNIN from MS-DOS mode.\n",
                   wins[i].dir);
            return 1;
        }
    }
    sprintf(cfg, "%c:\\CONFIG.SYS", bootdrv);
    cfg_find(cfg, dir);
    /* the package's own directory (where this program was started from) is the installation
       source or a backup: its files are deleted only when CONFIG.SYS loads the driver from
       there */
    own_dir(own, argv[0]);
    if (!dir[0]) {
        sprintf(f, "%c:\\PLATDRV", bootdrv);
        join(cfg2, f, SYSFILE);
        if (exists(cfg2) && stricmp(f, own))
            strcpy(dir, f);
    }
    if (!yes) {
        printf("This removes " PKG " from:\n");
        printf("  %s\n", cfg);
        for (i = 0; i < nwins; i++)
            printf("  %-24s %s\n", wins[i].dir, win_name(&wins[i]));
        if (dir[0] && !keep)
            printf("and deletes its files in %s\n", dir);
        if (stricmp(dir, own))
            printf("The files in %s are kept.\n", own);
        if (!ask_yes("Continue", 0)) {
            printf("Nothing changed.\n");
            return 1;
        }
        printf("\n");
    }
    for (i = 0; i < nwins; i++) {
        if (!win9x_restore_ready(IS9X(&wins[i]), wins[i].dir, ps2_restore)) {
            printf("  %s: PS/2 restore refused. CONFIG.SYS, SYSTEM.INI and "
                   "the PLAT files were not changed; run PLATUNIN again or "
                   "see plat9x.md.\n", wins[i].dir);
            return 1;
        }
    }
    if (cfg_remove(cfg, dir))
        return 1;
    for (i = 0; i < nwins; i++) {
        if (wins[i].ver < WV_30) {
            old_mouse_remove(&wins[i]);
            continue;
        }
        printf("%s (%s)\n", wins[i].dir, win_name(&wins[i]));
        if (windows_remove(&wins[i]))
            return 1;
    }
    inwin = 0;
    for (i = 0; i < nwins; i++)
        if (!stricmp(dir, wins[i].dir))
            inwin = 1;
    if (!keep && dir[0]) {
        printf("Removing files from %s\n", dir);
        for (i = 0; pkgfiles[i].name; i++) {
            const char *nm = pkgfiles[i].name;
            join(f, dir, nm);
            if (inwin && !stricmp(nm, "OEMSETUP.INF"))
                continue;
            switch (del_file(f)) {
            case 0:
                n++;
                break;
            case -1:
                report_delete_failure(f, 1);
                break;
            }
        }
        printf("  %d files deleted\n", n);
        if (!inwin && rmdir(dir) == 0)
            printf("  %s removed\n", dir);
    }
    flush_disks();
    printf("\n" PKG " is uninstalled%s.\n"
           "It stays in memory until the computer is restarted.\n",
           warnings ? " (see the warnings above)" : "");
    return 0;
}

/* /REBOOT: the uninstaller closes Windows and would start again with the driver still in
   memory; the computer restarts instead */
int main(int argc, char **argv)
{
    void (__far *reset)(void) = (void (__far *)(void))MK_FP(0xFFFF, 0);
    int r = uninstall(argc, argv);
    if (!reboot_after)
        return r;
    if (r) {
        printf("\nPress a key to return to Windows.\n");
        getch();
        return r;
    }
    printf("\nPress a key to restart the computer.\n");
    getch();
    flush_disks();
    *(unsigned short __far *)MK_FP(0x40, 0x72) = 0x1234;    /* warm start */
    outp(0x64, 0xFE);                                       /* keyboard controller reset */
    reset();
    return 0;
}
#endif
